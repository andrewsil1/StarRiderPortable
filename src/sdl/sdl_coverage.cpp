#include "sdl_coverage.hpp"
#include <SDL.h>
#define GL_GLEXT_PROTOTYPES
#include <SDL_opengl.h>
#include <array>
#include <string>

namespace sr::linux_host {
struct GpuCoverage::Impl {
#define GL_FUNCTIONS(X) \
 X(GetIntegerv) X(GetVertexAttribiv) X(GetVertexAttribPointerv) X(IsEnabled) X(UseProgram) \
 X(ActiveTexture) X(BindTexture) X(BindBuffer) X(VertexAttribPointer) X(EnableVertexAttribArray) \
 X(DisableVertexAttribArray) X(Enable) X(Disable) X(BlendFuncSeparate) X(BlendEquationSeparate) \
 X(Viewport) X(PixelStorei) X(GetError) X(CreateShader) X(ShaderSource) X(CompileShader) X(GetShaderiv) \
 X(GetShaderInfoLog) X(DeleteShader) X(CreateProgram) X(AttachShader) X(BindAttribLocation) \
 X(LinkProgram) X(GetProgramiv) X(GetProgramInfoLog) X(DeleteProgram) X(GetUniformLocation) \
 X(Uniform1i) X(Uniform4f) X(GenTextures) X(DeleteTextures) X(TexParameteri) X(TexImage2D) \
 X(TexSubImage2D) X(GenBuffers) X(DeleteBuffers) X(BufferData) X(DrawArrays)
#define DECLARE(name) decltype(&gl##name) name=nullptr;
    GL_FUNCTIONS(DECLARE)
#undef DECLARE
    GLuint program=0,buffer=0;
    std::array<GLuint,3> textures{};
    std::array<bool,3> allocated{};
    std::array<unsigned,3> texture_width{},texture_height{};
    GLint geometry=-1,scale=-1,hide=-1;
    bool desktop;
    bool bgra=false;
    std::vector<std::uint32_t> overlay,rgba;
    BezelCache bezel_cache;
    std::uint64_t uploaded_bezel_revision=0;

    explicit Impl(bool desktop):desktop(desktop) {
#define LOAD(name) name=reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)); if(!name)throw std::runtime_error("Missing GL coverage function: " #name);
        GL_FUNCTIONS(LOAD)
#undef LOAD
        bgra=desktop || SDL_GL_ExtensionSupported("GL_EXT_texture_format_BGRA8888");
    }
    ~Impl() {if(buffer)DeleteBuffers(1,&buffer);if(program)DeleteProgram(program);DeleteTextures(3,textures.data());}
    // SDL caches GL state. Restore every binding/state touched here before
    // returning, so subsequent SDL draws and resize handling see that cache.
    struct State {
        Impl& g;GLint program,active,buffer,viewport[4],textures[3];
        GLint attr_buffer,attr_size,attr_type,attr_normalized,attr_stride,attr_enabled;
        void* attr_pointer=nullptr;
        bool blend,scissor;GLint src_rgb,dst_rgb,src_alpha,dst_alpha,eq_rgb,eq_alpha;
        GLint unpack_alignment=4,unpack_row_length=0,unpack_skip_rows=0,unpack_skip_pixels=0;
        explicit State(Impl& g):g(g) {
            g.GetIntegerv(GL_CURRENT_PROGRAM,&program);g.GetIntegerv(GL_ACTIVE_TEXTURE,&active);
            for(unsigned i=0;i<3;++i){g.ActiveTexture(GL_TEXTURE0+i);g.GetIntegerv(GL_TEXTURE_BINDING_2D,&textures[i]);}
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
            for(unsigned i=0;i<3;++i){g.ActiveTexture(GL_TEXTURE0+i);g.BindTexture(GL_TEXTURE_2D,textures[i]);}g.ActiveTexture(active);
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
        try {fs=compile(GL_FRAGMENT_SHADER,prefix+R"(
uniform sampler2D background_image,overlay_image,bezel_image;
uniform vec4 geometry;
uniform vec4 coverage_scale;
uniform int hide_bezel;
void main() {
    vec2 position=vec2(gl_FragCoord.x-geometry.z,geometry.y-(gl_FragCoord.y-geometry.w));
    vec2 source=(floor(position*vec2(640.0,480.0)/geometry.xy)+0.5)/vec2(640.0,480.0);
    if(hide_bezel==0) {
        vec4 frame=texture2D(bezel_image,position/geometry.xy);
        if(!all(equal(frame.rgb,vec3(1.0,0.0,1.0)))) {gl_FragColor=frame;return;}
    }
    vec2 p=position*coverage_scale.xy;
    vec2 f=fract(p);
    vec2 uv=(floor(p)+min(f*coverage_scale.zw,0.5)+max((f-1.0)*coverage_scale.zw+0.5,0.0))/vec2(320.0,260.0);
    vec4 ink=texture2D(overlay_image,uv);
    if(ink.a==1.0) {gl_FragColor=ink;return;}
    vec4 background=texture2D(background_image,source);
    gl_FragColor=vec4(ink.rgb+background.rgb*(1.0-ink.a),1.0);
}
)");} catch(...){DeleteShader(vs);throw;}
        program=CreateProgram();AttachShader(program,vs);AttachShader(program,fs);BindAttribLocation(program,0,"position");LinkProgram(program);
        DeleteShader(vs);DeleteShader(fs);GLint ok=0;GetProgramiv(program,GL_LINK_STATUS,&ok);
        if(!ok){char log[2048]{};GetProgramInfoLog(program,sizeof(log),nullptr,log);throw std::runtime_error(std::string("GL coverage link: ")+log);}
        UseProgram(program);Uniform1i(GetUniformLocation(program,"background_image"),0);
        Uniform1i(GetUniformLocation(program,"overlay_image"),1);Uniform1i(GetUniformLocation(program,"bezel_image"),2);
        geometry=GetUniformLocation(program,"geometry");scale=GetUniformLocation(program,"coverage_scale");hide=GetUniformLocation(program,"hide_bezel");
        GenTextures(3,textures.data());GenBuffers(1,&buffer);BindBuffer(GL_ARRAY_BUFFER,buffer);
        constexpr float vertices[]={-1,-1,1,-1,-1,1,1,1};BufferData(GL_ARRAY_BUFFER,sizeof(vertices),vertices,GL_STATIC_DRAW);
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
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,slot==1?GL_LINEAR:GL_NEAREST);
            TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,slot==1?GL_LINEAR:GL_NEAREST);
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
        const bool have_bezel=!layers.hide_bezel && bezel_cache.prepare(layers.bezel,
            layers.bezel_width,layers.bezel_height,area.width,area.height);
        if(have_bezel && uploaded_bezel_revision!=bezel_cache.revision()) {
            upload(2,bezel_cache.pixels(),area.width,area.height);uploaded_bezel_revision=bezel_cache.revision();
        } else if(!allocated[2])upload(2,std::vector<std::uint32_t>(1,0xffff00ffu),1,1);
        for(unsigned i=0;i<3;++i){ActiveTexture(GL_TEXTURE0+i);BindTexture(GL_TEXTURE_2D,textures[i]);}
        UseProgram(program);Uniform4f(geometry,area.width,area.height,area.x,output_height-area.y-area.height);
        Uniform4f(scale,320.f/area.width,260.f/area.height,area.width/320.f,area.height/260.f);
        Uniform1i(hide,layers.hide_bezel || !have_bezel);
        Viewport(area.x,output_height-area.y-area.height,area.width,area.height);Disable(GL_BLEND);Disable(GL_SCISSOR_TEST);
        BindBuffer(GL_ARRAY_BUFFER,buffer);VertexAttribPointer(0,2,GL_FLOAT,GL_FALSE,0,nullptr);EnableVertexAttribArray(0);
        DrawArrays(GL_TRIANGLE_STRIP,0,4);
        const auto error=GetError();if(error!=GL_NO_ERROR)throw std::runtime_error("GL coverage draw error "+std::to_string(error));
    }
};
GpuCoverage::GpuCoverage(bool desktop):p(std::make_unique<Impl>(desktop)){}
GpuCoverage::~GpuCoverage()=default;
void GpuCoverage::draw(const DisplayLayers& layers,DisplayViewport area,unsigned height){p->draw(layers,area,height);}
std::uint64_t GpuCoverage::bezel_revision() const {return p->bezel_cache.revision();}
}
