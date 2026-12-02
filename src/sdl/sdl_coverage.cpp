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
    std::array<GLuint,6> textures{};
    std::array<bool,6> allocated{};
    std::array<unsigned,6> texture_width{},texture_height{};
    GLint geometry=-1,scale=-1,hide=-1,bezel_arc=-1;
    GLint video_params=-1, rf_params=-1, rf_enable=-1, rf_glow=-1;
    GLuint vertical_program=0,vertical_target=0;
    GLint vertical_geometry=-1;
    unsigned vertical_height=0;
    std::shared_ptr<const std::vector<std::uint32_t>> vertical_disc;
    // Keep diagnostic paths in the same binary, so A/B tests share the exact
    // core, decoder, startup cache and build options.
    enum class Filter { direct, separable, linear, none };
    Filter filter=Filter::separable;
    std::shared_ptr<const std::vector<std::uint32_t>> uploaded_disc, uploaded_second_disc;
    bool desktop;
    const bool curved_bezel=std::getenv("SR_EXPERIMENT_RF_BEZEL_ARC")!=nullptr;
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
        DeleteTextures(6,textures.data());
    }
    // SDL caches GL state. Restore every binding/state touched here before
    // returning, so subsequent SDL draws and resize handling see that cache.
    struct State {
        Impl& g;GLint program,active,buffer,framebuffer,viewport[4],textures[6];
        GLint attr_buffer,attr_size,attr_type,attr_normalized,attr_stride,attr_enabled;
        void* attr_pointer=nullptr;
        bool blend,scissor;GLint src_rgb,dst_rgb,src_alpha,dst_alpha,eq_rgb,eq_alpha;
        GLint unpack_alignment=4,unpack_row_length=0,unpack_skip_rows=0,unpack_skip_pixels=0;
        explicit State(Impl& g):g(g) {
            g.GetIntegerv(GL_CURRENT_PROGRAM,&program);g.GetIntegerv(GL_ACTIVE_TEXTURE,&active);
            for(unsigned i=0;i<6;++i){g.ActiveTexture(GL_TEXTURE0+i);g.GetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);}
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
            for(unsigned i=0;i<6;++i){g.ActiveTexture(GL_TEXTURE0+i);g.BindTexture(GL_TEXTURE_2D,textures[i]);}g.ActiveTexture(active);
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
uniform vec4 rf_pan;
uniform vec4 rf_visible;
uniform sampler2D rf_second_disc;
uniform vec4 rf_glow;
// Convert sRGB to light before applying decay, then encode for display.
vec3 fade_field(vec3 rgb,float gain) {
    vec3 linear=mix(rgb/12.92,pow((rgb+0.055)/1.055,vec3(2.4)),step(vec3(0.04045),rgb))*gain;
    return mix(linear*12.92,1.055*pow(linear,vec3(1.0/2.4))-0.055,step(vec3(0.0031308),linear));
}
uniform int hide_bezel;
uniform int bezel_arc;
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
    if(bezel_arc!=0 && hide_bezel==0) {
        // Shape one continuous opening. Its shoulders narrow at the top
        // and turn down into the original vertical edges with no flat ledge.
        vec2 logical=position*vec2(640.0,480.0)/geometry.xy;
        const float side=128.0/9.0;       // HD bitmap's opening begins at x=32/1440
        const float shoulder=320.0-side;
        const float top_half_width=145.0; // leaves the whole first-line antenna visible
        const float join_height=320.0/9.0; // HD bitmap sides run straight below y=80/1080
        if(logical.y<join_height && abs(logical.x-320.0)<shoulder+1.0) {
            float t=logical.y/join_height;
            float half_width=mix(top_half_width,shoulder,t*(2.0-t));
            float distance=abs(logical.x-320.0);
            float feather=0.5*640.0/geometry.x;
            float opacity=smoothstep(half_width-feather,half_width+feather,distance);
            // Preserve the original edge sampling exactly at the tangent.
            opacity=mix(opacity,frame.a,smoothstep(join_height-2.0,join_height,logical.y));
            if(opacity<frame.a)frame*=opacity/frame.a;
            else if(opacity>frame.a) {
                // Carry the existing charcoal texture through the extra
                // corner material without moving or covering the game raster.
                vec2 uv=vec2(position.x/geometry.x,min(logical.y,18.0)/480.0);
                frame+=vec4(texture2D(bezel_image,uv).rgb,1.0)*(opacity-frame.a);
            }
        }
    }
    if(frame.a==1.0) {gl_FragColor=frame;return;}
    // RF video and foreground share the MAME scanout crop. The horizontal
    // PROM maps logical VGG column zero to native output column 48. A
    // logical cell spans two output columns and two interleaved rows.
    // Native crop origin (60,32) therefore starts at logical cell (6,16).
    vec2 p=position*coverage_scale.xy+vec2(6.0,16.0)*video_params.w;
    vec2 f=fract(p);
    vec2 uv=(floor(p)+min(f*coverage_scale.zw,0.5)+max((f-1.0)*coverage_scale.zw+0.5,0.0))/vec2(320.0,260.0);
    vec4 ink=texture2D(overlay_image,uv);
    vec4 background=texture2D(background_image,source);
    if(video_params.z>2.5) {
        // Native RF capture aperture: x=60..683, y=32..511. Use line parity
        // from that aperture, not the resized desktop viewport's parity.
        // Bypass begins at y=362 even if the ROM keeps expansion requested.
        // Map the viewport to the reference scanout before selecting A or B.
        // The captured road uses two horizontal mappings: the bypass samples
        // at 9/8 source pixels per scanout pixel, and the expanded road at
        // half that rate. The origins and line offsets are registration values
        // for this capture, including the distinct fixed rear-view alignment.
        const float road_bypass_scale = 1.125;
        const float road_expanded_scale = 0.5625;
        const float pan_to_source_pixels = 1.125;
        const float expanded_source_origin = 514.75;
        const float bypass_origin_correction = 49.75;
        vec2 n=floor(position*vec2(624.0,480.0)/geometry.xy)+vec2(60.0,32.0);
        bool a=mod(n.y,2.0)<0.5;
        if((a?rf_visible.x:rf_visible.y)>0.5) {
            const float road_end_line = 362.0;
            const float expanded_line_offset = 10.0, bypass_line_offset = 12.0;
            bool expand=n.y<road_end_line && (a?rf_pan.z:rf_pan.w)>0.5;
            float sx=expand ? n.x*road_expanded_scale+expanded_source_origin-(a?rf_pan.x:rf_pan.y)*pan_to_source_pixels
                            : n.x*road_bypass_scale-bypass_origin_correction;
            float sy=n.y+(expand?expanded_line_offset:bypass_line_offset);
            // Read at the center of the matching line; never interpolate
            // between fields with different capture times.
            const vec2 captured_size = vec2(720.0,524.0);
            if(sx>=0.0 && sx<captured_size.x) {
                vec2 disc_uv=(vec2(floor(sx),sy)+0.5)/captured_size;
                background=(a?rf_glow.z:rf_glow.w)>0.5?texture2D(rf_second_disc,disc_uv):texture2D(disc_image,disc_uv);
                float gain=a?rf_glow.x:rf_glow.y;
                if(gain<1.0)background.rgb=fade_field(background.rgb,gain);
            }
        }
    } else if(video_params.z>0.5 && (video_params.z>1.5 || position.x>=geometry.x*0.5)) {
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
        rf_params=GetUniformLocation(program,"rf_pan");rf_enable=GetUniformLocation(program,"rf_visible");
        Uniform1i(GetUniformLocation(program,"vertical_image"),4);
        Uniform1i(GetUniformLocation(program,"rf_second_disc"),5);
        rf_glow=GetUniformLocation(program,"rf_glow");
        geometry=GetUniformLocation(program,"geometry");scale=GetUniformLocation(program,"coverage_scale");hide=GetUniformLocation(program,"hide_bezel");
        bezel_arc=GetUniformLocation(program,"bezel_arc");
        GenTextures(6,textures.data());GenBuffers(1,&buffer);BindBuffer(GL_ARRAY_BUFFER,buffer);
        constexpr float vertices[]={-1,-1,1,-1,-1,1,1,1};BufferData(GL_ARRAY_BUFFER,sizeof(vertices),vertices,GL_STATIC_DRAW);
    }
    void prepare_vertical(const DisplayLayers& layers,unsigned height,GLint previous_target) {
        if(layers.rf_pair || filter!=Filter::separable || !layers.disc_source || (vertical_disc==layers.disc_source && vertical_height==height))return;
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
            // Registered RF uses a discrete source grid. Nearest prevents
            // normalized-coordinate roundoff from leaking a neighboring RGB
            // value, especially between two different field scan times.
            const bool rf_disc=slot==3 && width==720 && height==524;
            const auto sampling=slot==1 || (slot==3 && !rf_disc && filter==Filter::linear)?GL_LINEAR:GL_NEAREST;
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
        const auto &rf=layers.rf_pair;
        if(rf) {
            static const std::vector<std::uint32_t> black{0xff000000u};
            if(!allocated[0] || texture_width[0]!=1)upload(0,black,1,1);
            if(rf->field[0].pan>511 || rf->field[1].pan>511)
                throw std::runtime_error("RF pan exceeds 9-bit range");
        } else {
            if(layers.background.size()!=output_pixels)throw std::runtime_error("Invalid GPU background dimensions");
            upload(0,layers.background,640,480);
        }
        layers.overlay.texture_pixels(overlay);upload(1,overlay,320,260);
        // The queued field owns this picture; only the GL owner touches the
        // upload. Pan-only fields reuse the source texture, including on GLES.
        const bool rolling=rf && layers.rf_rolling;
        const auto &pictures=layers.rf_rolling_sources;
        const bool sample_disc=rolling?(pictures[0] || pictures[1]):
            (rf || filter!=Filter::none) && bool(layers.disc_source);
        std::array<float,2> use_second{};
        if(rolling) {
            // Keep both textures resident during a picture change. A matched
            // pair shares a texture; only a newly requested picture uploads.
            auto ensure=[&](const auto& picture,const auto& preserve) {
                if(!picture || picture==uploaded_disc)return 0.f;
                if(picture==uploaded_second_disc)return 1.f;
                if(uploaded_disc && uploaded_disc==preserve) {
                    upload(5,*picture,720,524);uploaded_second_disc=picture;return 1.f;
                }
                upload(3,*picture,720,524);uploaded_disc=picture;return 0.f;
            };
            use_second[0]=ensure(pictures[0],pictures[1]);
            use_second[1]=ensure(pictures[1],pictures[0]);
        }
        const unsigned disc_width=rf?720:760, disc_height=rf?524:488;
        if(sample_disc && !rolling) {
            if(layers.disc_source->size()!=disc_width*disc_height)throw std::runtime_error("Invalid GPU disc dimensions");
            if(uploaded_disc!=layers.disc_source) {
                upload(3,*layers.disc_source,disc_width,disc_height);uploaded_disc=layers.disc_source;
            }
        } else if(!allocated[3])upload(3,std::vector<std::uint32_t>(1,0xff000000u),1,1);
        const bool have_bezel=!layers.hide_bezel && bezel_cache.prepare(layers.bezel,
            layers.bezel_width,layers.bezel_height,area.width,area.height);
        if(have_bezel && uploaded_bezel_revision!=bezel_cache.revision()) {
            upload(2,bezel_cache.pixels(),area.width,area.height);uploaded_bezel_revision=bezel_cache.revision();
        } else if(!allocated[2])upload(2,std::vector<std::uint32_t>(1,0xffff00ffu),1,1);
        for(unsigned i=0;i<6;++i){ActiveTexture(GL_TEXTURE0+i);BindTexture(GL_TEXTURE_2D,textures[i]);}
        prepare_vertical(layers,area.height,saved.framebuffer);
        UseProgram(program);Uniform4f(geometry,area.width,area.height,area.x,output_height-area.y-area.height);
        const float overlay_width=rf?312.f:320.f, overlay_height=rf?240.f:260.f;
        Uniform4f(scale,overlay_width/area.width,overlay_height/area.height,
            area.width/overlay_width,area.height/overlay_height);
        Uniform1i(hide,layers.hide_bezel || !have_bezel);
        Uniform1i(bezel_arc,rf && curved_bezel);
        Uniform4f(video_params,float(layers.disc_displacement),layers.disc_expanded?2.f:1.f,
            sample_disc?(rf?3.f:layers.disc_full_gpu?2.f:1.f):0.f,rf?1.f:0.f);
        if(rf){
            const auto &a=rf->field[0], &b=rf->field[1];
            Uniform4f(rf_params,float(a.pan),float(b.pan),float(a.expand),float(b.expand));
            Uniform4f(rf_enable,float(a.video_enabled),float(b.video_enabled),0.f,0.f);
            Uniform4f(rf_glow,layers.rf_light_gain[0],layers.rf_light_gain[1],use_second[0],use_second[1]);
        }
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
