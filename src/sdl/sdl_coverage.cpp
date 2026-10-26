#include "sdl_coverage.hpp"
#include <SDL.h>
#define GL_GLEXT_PROTOTYPES
#include <SDL_opengl.h>
#include <array>
#include <cstdlib>
#include <iostream>
#include <string>

namespace sr::linux_host {
struct GpuCoverage::Impl {
#define GL_FUNCTIONS(X) \
 X(GetIntegerv) X(GetString) X(GetVertexAttribiv) X(GetVertexAttribPointerv) X(IsEnabled) X(UseProgram) \
 X(ActiveTexture) X(BindTexture) X(BindBuffer) X(VertexAttribPointer) X(EnableVertexAttribArray) \
 X(DisableVertexAttribArray) X(Enable) X(Disable) X(BlendFuncSeparate) X(BlendEquationSeparate) \
 X(Viewport) X(PixelStorei) X(GetError) X(CreateShader) X(ShaderSource) X(CompileShader) X(GetShaderiv) \
 X(GetShaderInfoLog) X(DeleteShader) X(CreateProgram) X(AttachShader) X(BindAttribLocation) \
 X(LinkProgram) X(GetProgramiv) X(GetProgramInfoLog) X(DeleteProgram) X(GetUniformLocation) \
 X(Uniform1i) X(Uniform4f) X(GenTextures) X(DeleteTextures) X(TexParameteri) X(TexImage2D) \
 X(TexSubImage2D) X(GenBuffers) X(DeleteBuffers) X(BufferData) X(DrawArrays) \
 X(GenFramebuffers) X(DeleteFramebuffers) X(BindFramebuffer) X(FramebufferTexture2D) X(CheckFramebufferStatus)
#define DECLARE(name) decltype(&gl##name) name=nullptr;
    GL_FUNCTIONS(DECLARE)
#undef DECLARE
    GLuint program=0,buffer=0;
    std::array<GLuint,5> textures{};
    std::array<bool,4> allocated{};
    std::array<unsigned,4> texture_width{},texture_height{};
    GLint geometry=-1,scale=-1,hide=-1;
    GLint video_params=-1;
    GLuint vertical_program=0,vertical_target=0;
    GLint vertical_geometry=-1;
    unsigned vertical_height=0;
    std::shared_ptr<const std::vector<std::uint32_t>> vertical_disc;
    // Keep diagnostic paths in the same binary, so A/B tests share the exact
    // core, decoder, startup cache and build options.
    enum class Filter { direct, separable, linear, none };
    Filter filter=Filter::separable;
    std::shared_ptr<const std::vector<std::uint32_t>> uploaded_disc;
    bool desktop;
    bool sized_half=false;
    bool bgra=false;
    std::vector<std::uint32_t> overlay,rgba;
    BezelCache bezel_cache;
    std::uint64_t uploaded_bezel_revision=0;

    explicit Impl(bool desktop,VideoFilter requested):desktop(desktop) {
#define LOAD(name) name=reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)); if(!name)throw std::runtime_error("Missing GL coverage function: " #name);
        GL_FUNCTIONS(LOAD)
#undef LOAD
        bgra=desktop || SDL_GL_ExtensionSupported("GL_EXT_texture_format_BGRA8888");
        // SDL's attribute can retain the requested ES 2 version even when Mesa
        // creates ES 3. Query the actual context before choosing the sized format.
        const std::string version=reinterpret_cast<const char*>(GetString(GL_VERSION));
        sized_half=desktop || version.find("OpenGL ES 3.")!=std::string::npos;
        if(requested==VideoFilter::none)filter=Filter::none;
        else if(resolve_video_filter(requested)==VideoFilter::bilinear)filter=Filter::linear;
        else if(const char* choice=std::getenv("STARRIDER_GL_CUBIC")) {
            const std::string value=choice;
            if(value=="direct")filter=Filter::direct;
            else if(value!="separable")throw std::runtime_error("STARRIDER_GL_CUBIC must be direct or separable");
        }
        if(filter==Filter::separable && !desktop &&
           !(SDL_GL_ExtensionSupported("GL_OES_texture_half_float") &&
             (SDL_GL_ExtensionSupported("GL_EXT_color_buffer_half_float") || SDL_GL_ExtensionSupported("GL_EXT_color_buffer_float"))))
            filter=Filter::direct;
        if(filter==Filter::separable && !half_target_supported())filter=Filter::direct;
        std::cout<<"Disc sampler: "<<(filter==Filter::separable?"cached separable RGBA16F cubic":
                                      filter==Filter::none?"none (CPU/nearest)":
                                      filter==Filter::linear?"bilinear":
                                      "direct 16-fetch cubic")<<std::endl;
    }
    ~Impl() {
        if(buffer)DeleteBuffers(1,&buffer);if(program)DeleteProgram(program);
        if(vertical_program)DeleteProgram(vertical_program);if(vertical_target)DeleteFramebuffers(1,&vertical_target);
        DeleteTextures(5,textures.data());
    }
    // SDL caches GL state. Restore every binding/state touched here before
    // returning, so subsequent SDL draws and resize handling see that cache.
    struct State {
        Impl& g;GLint program,active,buffer,framebuffer,viewport[4],textures[5];
        GLint attr_buffer,attr_size,attr_type,attr_normalized,attr_stride,attr_enabled;
        void* attr_pointer=nullptr;
        bool blend,scissor;GLint src_rgb,dst_rgb,src_alpha,dst_alpha,eq_rgb,eq_alpha;
        GLint unpack_alignment=4,unpack_row_length=0,unpack_skip_rows=0,unpack_skip_pixels=0;
        explicit State(Impl& g):g(g) {
            g.GetIntegerv(GL_CURRENT_PROGRAM,&program);g.GetIntegerv(GL_ACTIVE_TEXTURE,&active);
            for(unsigned i=0;i<5;++i){g.ActiveTexture(GL_TEXTURE0+i);g.GetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);}
            g.GetIntegerv(GL_FRAMEBUFFER_BINDING,&framebuffer);
            g.GetIntegerv(GL_ARRAY_BUFFER_BINDING,&buffer);g.GetIntegerv(GL_VIEWPORT,viewport);
            g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING,&attr_buffer);
            g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_SIZE,&attr_size);g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_TYPE,&attr_type);
            g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_NORMALIZED,&attr_normalized);g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_STRIDE,&attr_stride);
            g.GetVertexAttribiv(0,GL_VERTEX_ATTRIB_ARRAY_ENABLED,&attr_enabled);g.GetVertexAttribPointerv(0,GL_VERTEX_ATTRIB_ARRAY_POINTER,&attr_pointer);
            blend=g.IsEnabled(GL_BLEND);scissor=g.IsEnabled(GL_SCISSOR_TEST);
            g.GetIntegerv(GL_BLEND_SRC_RGB,&src_rgb);g.GetIntegerv(GL_BLEND_DST_RGB,&dst_rgb);
            g.GetIntegerv(GL_BLEND_SRC_ALPHA,&src_alpha);g.GetIntegerv(GL_BLEND_DST_ALPHA,&dst_alpha);
            g.GetIntegerv(GL_BLEND_EQUATION_RGB,&eq_rgb);g.GetIntegerv(GL_BLEND_EQUATION_ALPHA,&eq_alpha);
            g.GetIntegerv(GL_UNPACK_ALIGNMENT,&unpack_alignment);
            if(g.desktop) {
                g.GetIntegerv(GL_UNPACK_ROW_LENGTH,&unpack_row_length);
                g.GetIntegerv(GL_UNPACK_SKIP_ROWS,&unpack_skip_rows);g.GetIntegerv(GL_UNPACK_SKIP_PIXELS,&unpack_skip_pixels);
            }
        }
        ~State() {
            g.UseProgram(program);
            for(unsigned i=0;i<5;++i){g.ActiveTexture(GL_TEXTURE0+i);g.BindTexture(GL_TEXTURE_2D,textures[i]);}g.ActiveTexture(active);
            g.BindFramebuffer(GL_FRAMEBUFFER,framebuffer);
            g.BindBuffer(GL_ARRAY_BUFFER,attr_buffer);g.VertexAttribPointer(0,attr_size,attr_type,attr_normalized,attr_stride,attr_pointer);
            if(attr_enabled)g.EnableVertexAttribArray(0);else g.DisableVertexAttribArray(0);
            g.BindBuffer(GL_ARRAY_BUFFER,buffer);g.Viewport(viewport[0],viewport[1],viewport[2],viewport[3]);
            g.BlendFuncSeparate(src_rgb,dst_rgb,src_alpha,dst_alpha);g.BlendEquationSeparate(eq_rgb,eq_alpha);
            if(blend)g.Enable(GL_BLEND);else g.Disable(GL_BLEND);
            if(scissor)g.Enable(GL_SCISSOR_TEST);else g.Disable(GL_SCISSOR_TEST);
            g.PixelStorei(GL_UNPACK_ALIGNMENT,unpack_alignment);
            if(g.desktop) {
                g.PixelStorei(GL_UNPACK_ROW_LENGTH,unpack_row_length);
                g.PixelStorei(GL_UNPACK_SKIP_ROWS,unpack_skip_rows);g.PixelStorei(GL_UNPACK_SKIP_PIXELS,unpack_skip_pixels);
            }
        }
    };
    bool half_target_supported() {
        // Extension strings alone do not prove a texture format is renderable.
        // Probe it without changing SDL's bindings; unsupported devices retain
        // the direct, full cubic kernel rather than a lower-fidelity substitute.
        State saved(*this);GLuint texture=0,target=0;
        GenTextures(1,&texture);GenFramebuffers(1,&target);
        ActiveTexture(GL_TEXTURE4);BindTexture(GL_TEXTURE_2D,texture);
        TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        TexImage2D(GL_TEXTURE_2D,0,sized_half?GL_RGBA16F:GL_RGBA,1,1,0,GL_RGBA,sized_half?GL_HALF_FLOAT:0x8d61,nullptr);
        BindFramebuffer(GL_FRAMEBUFFER,target);FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,texture,0);
        const bool complete=CheckFramebufferStatus(GL_FRAMEBUFFER)==GL_FRAMEBUFFER_COMPLETE;
        const auto error=GetError();DeleteFramebuffers(1,&target);DeleteTextures(1,&texture);
        return complete && error==GL_NO_ERROR;
    }
    GLuint compile(GLenum type,const std::string& source) {
        const auto id=CreateShader(type);const char* text=source.c_str();ShaderSource(id,1,&text,nullptr);CompileShader(id);
        GLint ok=0;GetShaderiv(id,GL_COMPILE_STATUS,&ok);
        if(!ok){char log[2048]{};GetShaderInfoLog(id,sizeof(log),nullptr,log);DeleteShader(id);throw std::runtime_error(std::string("GL coverage shader: ")+log);}
        return id;
    }
    void initialize() {
        const std::string prefix=desktop?"#version 120\n":"#version 100\nprecision highp float;\nprecision highp sampler2D;\n";
        const auto vs=compile(GL_VERTEX_SHADER,prefix+"attribute vec2 position; void main(){gl_Position=vec4(position,0.0,1.0);}");
        GLuint fs=0;
        const std::string selection=filter==Filter::separable?"#define SEPARABLE\n":
                                    filter==Filter::linear || filter==Filter::none?"#define LINEAR\n":"";
        try {fs=compile(GL_FRAGMENT_SHADER,prefix+selection+R"(
uniform sampler2D background_image,overlay_image,bezel_image,disc_image,vertical_image;
uniform vec4 geometry;
uniform vec4 coverage_scale;
uniform vec4 video_params;
uniform int hide_bezel;
float cubic_weight(float t) {
    t=abs(t);const float a=-0.75;
    return t<=1.0 ? (a+2.0)*t*t*t-(a+3.0)*t*t+1.0 : (t<2.0 ? a*t*t*t-5.0*a*t*t+8.0*a*t-4.0*a : 0.0);
}
vec4 disc_texel(vec2 p,vec4 bounds) {
    return texture2D(disc_image,(clamp(p,bounds.xy,bounds.zw)+0.5)/vec2(760.0,488.0));
}
vec4 smooth_disc(vec2 p,vec4 bounds) {
#ifdef LINEAR
    return disc_texel(p,bounds);
#else
    vec2 base=floor(p),f=fract(p);vec4 sum=vec4(0.0);
#ifdef SEPARABLE
    // Vertical cubic is already evaluated at this final viewport row. Its
    // signed values survive in RGBA16F; apply the original 2D clamp only once.
    float t=f.x,t2=t*t,t3=t2*t;
    vec4 w=vec4(-0.75*t+1.5*t2-0.75*t3,1.0-2.25*t2+1.25*t3,
                0.75*t+1.5*t2-1.25*t3,-0.75*t2+0.75*t3);
    float v=gl_FragCoord.y; // converted to viewport-local, bottom-up below
    v=(v-geometry.w)/geometry.y;
    sum=texture2D(vertical_image,vec2((clamp(base.x-1.0,bounds.x,bounds.z)+0.5)/760.0,v))*w.x
       +texture2D(vertical_image,vec2((clamp(base.x,bounds.x,bounds.z)+0.5)/760.0,v))*w.y
       +texture2D(vertical_image,vec2((clamp(base.x+1.0,bounds.x,bounds.z)+0.5)/760.0,v))*w.z
       +texture2D(vertical_image,vec2((clamp(base.x+2.0,bounds.x,bounds.z)+0.5)/760.0,v))*w.w;
#else
    for(int y=-1;y<=2;++y)for(int x=-1;x<=2;++x)
        sum+=disc_texel(base+vec2(float(x),float(y)),bounds)*cubic_weight(float(x)-f.x)*cubic_weight(float(y)-f.y);
#endif
    vec4 a=disc_texel(base,bounds),b=disc_texel(base+vec2(1.0,0.0),bounds);
    vec4 c=disc_texel(base+vec2(0.0,1.0),bounds),d=disc_texel(base+vec2(1.0,1.0),bounds);
    return clamp(sum,min(min(a,b),min(c,d)),max(max(a,b),max(c,d)));
#endif
}
void main() {
    vec2 position=vec2(gl_FragCoord.x-geometry.z,geometry.y-(gl_FragCoord.y-geometry.w));
    vec2 source=(floor(position*vec2(640.0,480.0)/geometry.xy)+0.5)/vec2(640.0,480.0);
    vec4 frame=hide_bezel==0?texture2D(bezel_image,position/geometry.xy):vec4(0.0);
    if(frame.a==1.0) {gl_FragColor=frame;return;}
    vec2 p=position*coverage_scale.xy;
    vec2 f=fract(p);
    vec2 uv=(floor(p)+min(f*coverage_scale.zw,0.5)+max((f-1.0)*coverage_scale.zw+0.5,0.0))/vec2(320.0,260.0);
    vec4 ink=texture2D(overlay_image,uv);
    vec4 background=texture2D(background_image,source);
    if(video_params.z>0.5 && (video_params.z>1.5 || position.x>=geometry.x*0.5)) {
        vec2 logical=position*vec2(640.0,480.0)/geometry.xy;
        if(logical.y>=23.0 && logical.y<333.0) {
            float sx=(logical.x-video_params.x)/video_params.y;
            if(sx>=0.0 && sx<760.0)
                background=smooth_disc(vec2(sx,logical.y*520.0/480.0-25.0)-0.5,vec4(0.0,0.0,759.0,335.0));
        } else if(logical.x>=199.0 && logical.x<432.0 && logical.y>=334.0 && logical.y<444.0) {
            float sx=219.0+(logical.x-199.0)*301.0/233.0;
            float sy=336.0+logical.y*520.0/480.0-362.0;
            background=smooth_disc(vec2(sx,sy)-0.5,vec4(219.0,336.0,519.0,454.0));
        }
    }
    gl_FragColor=vec4(frame.rgb+(ink.rgb+background.rgb*(1.0-ink.a))*(1.0-frame.a),1.0);
}
)");} catch(...){DeleteShader(vs);throw;}
        program=CreateProgram();AttachShader(program,vs);AttachShader(program,fs);BindAttribLocation(program,0,"position");LinkProgram(program);
        DeleteShader(vs);DeleteShader(fs);GLint ok=0;GetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok){char log[2048]{};GetProgramInfoLog(program,sizeof(log),nullptr,log);throw std::runtime_error(std::string("GL coverage link: ")+log);}
        UseProgram(program);Uniform1i(GetUniformLocation(program,"background_image"),0);
        Uniform1i(GetUniformLocation(program,"overlay_image"),1);Uniform1i(GetUniformLocation(program,"bezel_image"),2);
        Uniform1i(GetUniformLocation(program,"disc_image"),3);video_params=GetUniformLocation(program,"video_params");
        Uniform1i(GetUniformLocation(program,"vertical_image"),4);
        geometry=GetUniformLocation(program,"geometry");scale=GetUniformLocation(program,"coverage_scale");hide=GetUniformLocation(program,"hide_bezel");
        GenTextures(5,textures.data());GenBuffers(1,&buffer);BindBuffer(GL_ARRAY_BUFFER,buffer);
        constexpr float vertices[]={-1,-1,1,-1,-1,1,1,1};BufferData(GL_ARRAY_BUFFER,sizeof(vertices),vertices,GL_STATIC_DRAW);
    }
    void prepare_vertical(const DisplayLayers& layers,unsigned height,GLint previous_target) {
        if(filter!=Filter::separable || !layers.disc_source || (vertical_disc==layers.disc_source && vertical_height==height))return;
        if(!vertical_program) {
            const std::string prefix=desktop?"#version 120\n":"#version 100\nprecision highp float;\nprecision highp sampler2D;\n";
            const auto vs=compile(GL_VERTEX_SHADER,prefix+"attribute vec2 position; void main(){gl_Position=vec4(position,0.0,1.0);}");
            GLuint fs=0;
            try {fs=compile(GL_FRAGMENT_SHADER,prefix+R"(
uniform sampler2D disc_image;
uniform vec4 geometry;
vec4 texel(float x,float y,float lo,float hi) {
    return texture2D(disc_image,vec2(x,(clamp(y,lo,hi)+0.5)/488.0));
}
void main() {
    float logical_y=(geometry.y-gl_FragCoord.y)*480.0/geometry.y;
    bool road=logical_y<333.0;
    float p=logical_y*520.0/480.0+(road?-25.0:-26.0)-0.5;
    float lo=road?0.0:336.0,hi=road?335.0:454.0;
    float base=floor(p),t=fract(p),t2=t*t,t3=t2*t;
    vec4 w=vec4(-0.75*t+1.5*t2-0.75*t3,1.0-2.25*t2+1.25*t3,
                0.75*t+1.5*t2-1.25*t3,-0.75*t2+0.75*t3);
    float x=gl_FragCoord.x/760.0;
    gl_FragColor=texel(x,base-1.0,lo,hi)*w.x+texel(x,base,lo,hi)*w.y
               +texel(x,base+1.0,lo,hi)*w.z+texel(x,base+2.0,lo,hi)*w.w;
}
)");}catch(...){DeleteShader(vs);throw;}
            vertical_program=CreateProgram();AttachShader(vertical_program,vs);AttachShader(vertical_program,fs);
            BindAttribLocation(vertical_program,0,"position");LinkProgram(vertical_program);DeleteShader(vs);DeleteShader(fs);
            GLint ok=0;GetProgramiv(vertical_program,GL_LINK_STATUS,&ok);
            if(!ok)throw std::runtime_error("GL vertical cubic link failed");
            UseProgram(vertical_program);Uniform1i(GetUniformLocation(vertical_program,"disc_image"),3);
            vertical_geometry=GetUniformLocation(vertical_program,"geometry");GenFramebuffers(1,&vertical_target);
        }
        ActiveTexture(GL_TEXTURE4);BindTexture(GL_TEXTURE_2D,textures[4]);
        if(vertical_height!=height) {
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            TexImage2D(GL_TEXTURE_2D,0,sized_half?GL_RGBA16F:GL_RGBA,760,height,0,GL_RGBA,sized_half?GL_HALF_FLOAT:0x8d61,nullptr);
        }
        BindFramebuffer(GL_FRAMEBUFFER,vertical_target);
        FramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,textures[4],0);
        const auto status=CheckFramebufferStatus(GL_FRAMEBUFFER);
        if(status!=GL_FRAMEBUFFER_COMPLETE)throw std::runtime_error("GL vertical cubic floating-point target unavailable status="+
            std::to_string(status)+" error="+std::to_string(GetError())+" sized="+std::to_string(sized_half));
        UseProgram(vertical_program);Uniform4f(vertical_geometry,760.f,float(height),0.f,0.f);
        Viewport(0,0,760,height);Disable(GL_BLEND);Disable(GL_SCISSOR_TEST);
        BindBuffer(GL_ARRAY_BUFFER,buffer);VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);EnableVertexAttribArray(0);
        DrawArrays(GL_TRIANGLE_STRIP,0,4);BindFramebuffer(GL_FRAMEBUFFER,previous_target);
        vertical_height=height;vertical_disc=layers.disc_source;
    }
    void upload(unsigned slot,const std::vector<std::uint32_t>& pixels,unsigned width,unsigned height) {
        ActiveTexture(GL_TEXTURE0+slot);BindTexture(GL_TEXTURE_2D,textures[slot]);
        const void* data=pixels.data();
        if(!bgra) {
            rgba.resize(pixels.size());
            for(std::size_t i=0;i<pixels.size();++i){const auto c=pixels[i];rgba[i]=(c&0xff00ff00u)|((c>>16)&255)|((c&255)<<16);}
            data=rgba.data();
        }
        const GLenum format=bgra?GL_BGRA:GL_RGBA;
        if(!allocated[slot] || texture_width[slot]!=width || texture_height[slot]!=height) {
            const auto sampling=slot==1 || (slot==3 && filter==Filter::linear)?GL_LINEAR:GL_NEAREST;
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,sampling);
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,sampling);
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            TexImage2D(GL_TEXTURE_2D,0,bgra && !desktop?GL_BGRA:GL_RGBA,width,height,0,format,GL_UNSIGNED_BYTE,data);allocated[slot]=true;
            texture_width[slot]=width;texture_height[slot]=height;
        } else TexSubImage2D(GL_TEXTURE_2D,0,0,0,width,height,format,GL_UNSIGNED_BYTE,data);
    }
    void draw(const DisplayLayers& layers,DisplayViewport area,unsigned output_height) {
        State saved(*this);if(!program)initialize();
        // SDL can leave a 640-pixel unpack stride after its own uploads. Our
        // overlay and resized bezel have different, tightly packed row sizes.
        // Reset for these uploads and restore SDL's state before returning.
        PixelStorei(GL_UNPACK_ALIGNMENT,4);
        if(desktop) {PixelStorei(GL_UNPACK_ROW_LENGTH,0);PixelStorei(GL_UNPACK_SKIP_ROWS,0);PixelStorei(GL_UNPACK_SKIP_PIXELS,0);}
        if(layers.background.size()!=output_pixels)throw std::runtime_error("Invalid GPU background dimensions");
        upload(0,layers.background,640,480);layers.overlay.texture_pixels(overlay);upload(1,overlay,320,260);
        // The queued field owns this picture; only the GL owner touches the
        // upload. Pan-only fields reuse the source texture, including on GLES.
        const bool sample_disc=filter!=Filter::none && layers.disc_source;
        if(sample_disc) {
            if(layers.disc_source->size()!=760*488)throw std::runtime_error("Invalid GPU disc dimensions");
            if(uploaded_disc!=layers.disc_source) {
                upload(3,*layers.disc_source,760,488);uploaded_disc=layers.disc_source;
            }
        } else if(!allocated[3])upload(3,std::vector<std::uint32_t>(1,0xff000000u),1,1);
        const bool have_bezel=!layers.hide_bezel && bezel_cache.prepare(layers.bezel,
            layers.bezel_width,layers.bezel_height,area.width,area.height);
        if(have_bezel && uploaded_bezel_revision!=bezel_cache.revision()) {
            upload(2,bezel_cache.pixels(),area.width,area.height);uploaded_bezel_revision=bezel_cache.revision();
        } else if(!allocated[2])upload(2,std::vector<std::uint32_t>(1,0xffff00ffu),1,1);
        for(unsigned i=0;i<5;++i){ActiveTexture(GL_TEXTURE0+i);BindTexture(GL_TEXTURE_2D,textures[i]);}
        prepare_vertical(layers,area.height,saved.framebuffer);
        UseProgram(program);Uniform4f(geometry,area.width,area.height,area.x,output_height-area.y-area.height);
        Uniform4f(scale,320.f/area.width,260.f/area.height,area.width/320.f,area.height/260.f);
        Uniform1i(hide,layers.hide_bezel || !have_bezel);
        Uniform4f(video_params,float(layers.disc_displacement),layers.disc_expanded?2.f:1.f,
            sample_disc?(layers.disc_full_gpu?2.f:1.f):0.f,0.f);
        Viewport(area.x,output_height-area.y-area.height,area.width,area.height);Disable(GL_BLEND);Disable(GL_SCISSOR_TEST);
        BindBuffer(GL_ARRAY_BUFFER,buffer);VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);EnableVertexAttribArray(0);
        DrawArrays(GL_TRIANGLE_STRIP,0,4);
        const auto error=GetError();if(error!=GL_NO_ERROR)throw std::runtime_error("GL coverage draw error "+std::to_string(error));
    }
};
GpuCoverage::GpuCoverage(bool desktop,VideoFilter filter):p(std::make_unique<Impl>(desktop,filter)){}
GpuCoverage::~GpuCoverage()=default;
void GpuCoverage::draw(const DisplayLayers& layers,DisplayViewport area,unsigned height){p->draw(layers,area,height);}
std::uint64_t GpuCoverage::bezel_revision() const {return p->bezel_cache.revision();}
}
