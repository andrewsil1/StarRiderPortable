#include "sdl_host.hpp"
#include "output_volume.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <iostream>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <thread>

namespace sr::linux_host {
namespace {
void check(int result,const char* operation) {
    if(result<0)throw std::runtime_error(std::string(operation)+": "+SDL_GetError());
}
void environment(const char* name,const std::string& value) {
    if(value!="auto")check(SDL_setenv(name,value.c_str(),1),"Set SDL driver");
}
using Joy=std::unique_ptr<SDL_Joystick,decltype(&SDL_JoystickClose)>;
unsigned integer(const std::string& text) {
    std::size_t end=0;const auto value=std::stoul(text,&end);
    if(end!=text.size() || text.empty() || text[0]=='-' || value>32767)
        throw std::invalid_argument("Invalid binding index: "+text);
    return unsigned(value);
}
std::vector<std::string> split(const std::string& text,char separator) {
    std::vector<std::string> parts;std::size_t start=0;
    for(;;) {
        const auto end=text.find(separator,start);parts.push_back(text.substr(start,end-start));
        if(end==std::string::npos)return parts;
        start=end+1;
    }
}
const std::array<std::string,15> action_names{
    "left","right","up","down","turbo","start1","start2","coin","test","advance","reset","quit","bezel","volume-up","volume-down"};
std::string joystick_path(int index) {
    const auto* path=SDL_JoystickPathForIndex(index);return path ? path : "";
}
std::string guid(int index) {
    std::array<char,33> text{};SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(index),text.data(),int(text.size()));
    return text.data();
}
bool same_path(const std::string& a,const std::string& b) {
    if(a==b)return true;
    std::error_code error;
    const auto first=std::filesystem::canonical(a,error);if(error)return false;
    const auto second=std::filesystem::canonical(b,error);return !error && first==second;
}
int resolve(const std::string& selector) {
    const int count=SDL_NumJoysticks();
    if(selector=="none")return -1;
    if(selector=="auto")return count ? 0 : -1;
    if(selector.starts_with("index:")) {
        const auto index=integer(selector.substr(6));return index<unsigned(count) ? int(index) : -1;
    }
    if(selector.starts_with("path:")) {
        for(int i=0;i<count;++i)if(same_path(selector.substr(5),joystick_path(i)))return i;
        return -1;
    }
    const auto separator=selector.find(':');
    if(separator==std::string::npos || (selector.substr(0,separator)!="guid" && selector.substr(0,separator)!="name"))
        throw std::invalid_argument("Invalid joystick selector: "+selector);
    auto value=selector.substr(separator+1);unsigned occurrence=0;
    const auto suffix=value.rfind('#');
    if(suffix!=std::string::npos) {occurrence=integer(value.substr(suffix+1));value.resize(suffix);}
    for(int i=0;i<count;++i) {
        const auto* name=SDL_JoystickNameForIndex(i);
        if((selector.starts_with("guid:") ? guid(i) : name ? name : "")==value && occurrence--==0)return i;
    }
    return -1;
}
}

Session::Session(const Options& options) {
    if(options.video_driver!="none")environment("SDL_VIDEODRIVER",options.video_driver);
    environment("SDL_AUDIODRIVER",options.audio_driver);
    if(options.drm_device>=0)SDL_SetHint(SDL_HINT_KMSDRM_DEVICE_INDEX,std::to_string(options.drm_device).c_str());
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,options.background_input ? "1" : "0");
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY,options.scale=="linear" ? "1" : "0");
    const auto flags=(options.video_driver!="none" ? SDL_INIT_VIDEO : 0)|SDL_INIT_JOYSTICK|SDL_INIT_EVENTS|SDL_INIT_TIMER|
        ((!options.no_audio && !options.test_inputs) ? SDL_INIT_AUDIO : 0);
    if(SDL_Init(flags)<0) {const std::string error=SDL_GetError();SDL_Quit();throw std::runtime_error("Initialize SDL: "+error);}
}
Session::~Session() {SDL_Quit();}
void list_drivers() {
    SDL_version version;SDL_GetVersion(&version);
    std::cout<<"SDL "<<unsigned(version.major)<<'.'<<unsigned(version.minor)<<'.'<<unsigned(version.patch)<<'\n';
    std::cout<<"Video drivers:";
    for(int i=0;i<SDL_GetNumVideoDrivers();++i)std::cout<<' '<<SDL_GetVideoDriver(i);
    std::cout<<"\nAudio drivers:";
    for(int i=0;i<SDL_GetNumAudioDrivers();++i)std::cout<<' '<<SDL_GetAudioDriver(i);
    std::cout<<"\nRenderers:";
    for(int i=0;i<SDL_GetNumRenderDrivers();++i) {SDL_RendererInfo info{};if(SDL_GetRenderDriverInfo(i,&info)==0)std::cout<<' '<<info.name;}
    std::cout<<'\n';
}
void list_devices() {
    const auto* video=SDL_GetCurrentVideoDriver();
    std::cout<<"Video driver: "<<(video ? video : "none (input inventory)")<<'\n';
    for(int i=0;i<SDL_GetNumVideoDisplays();++i) {
        SDL_DisplayMode mode{};check(SDL_GetCurrentDisplayMode(i,&mode),"Get display mode");
        std::cout<<"display "<<i<<": "<<SDL_GetDisplayName(i)<<' '<<mode.w<<'x'<<mode.h<<" @ "<<mode.refresh_rate<<" Hz\n";
    }
    if(const auto* driver=SDL_GetCurrentAudioDriver()) {
        std::cout<<"Audio driver: "<<driver<<'\n';
        const auto count=SDL_GetNumAudioDevices(0);check(count,"Enumerate audio devices");
        for(int i=0;i<count;++i)std::cout<<"audio "<<i<<": "<<SDL_GetAudioDeviceName(i,0)<<'\n';
    }
    const int count=SDL_NumJoysticks();
    check(count,"Enumerate joysticks");
    bool found=false;
    for(int i=0;i<count;++i) {
        const auto* name=SDL_JoystickNameForIndex(i);
        std::cout<<"joystick "<<i<<": "<<(name ? name : "unknown")<<" guid:"<<guid(i)<<" path:"<<joystick_path(i);
        Joy joystick(SDL_JoystickOpen(i),SDL_JoystickClose);
        if(joystick) {
            found=true;
            std::cout<<" axes="<<SDL_JoystickNumAxes(joystick.get())<<" buttons="<<SDL_JoystickNumButtons(joystick.get())<<" hats="<<SDL_JoystickNumHats(joystick.get());
        } else std::cout<<" unavailable: "<<SDL_GetError();
        std::cout<<'\n';
    }
    if(!found)std::cout<<"No active controllers found.\n";
}

Video::Video(const Options& options) {
    try {
        if(options.display>=SDL_GetNumVideoDisplays())throw std::runtime_error("Requested display is unavailable; use --list-devices");
        const auto position=SDL_WINDOWPOS_CENTERED_DISPLAY(options.display);
        Uint32 window_flags=SDL_WINDOW_RESIZABLE|SDL_WINDOW_ALLOW_HIGHDPI;
        if(options.renderer=="opengles2") {
            check(SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,SDL_GL_CONTEXT_PROFILE_ES),"Select GLES profile");
            check(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2),"Select GLES version");
            check(SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,0),"Select GLES version");
        }
        // An explicit GL renderer needs a GL-capable native window from its
        // creation, avoiding SDL's destroy/recreate path on Wayland.
        if(options.renderer=="opengl" || options.renderer=="opengles2")window_flags|=SDL_WINDOW_OPENGL;
        window_=SDL_CreateWindow("Star Rider",position,position,options.width,options.height,window_flags);
        if(!window_)throw std::runtime_error(std::string("Create window: ")+SDL_GetError());
        if(options.fullscreen=="exclusive") {
            SDL_DisplayMode requested{};requested.w=options.width;requested.h=options.height;
            SDL_DisplayMode closest{};
            if(!SDL_GetClosestDisplayMode(options.display,&requested,&closest) || closest.w!=requested.w || closest.h!=requested.h)
                throw std::runtime_error("Requested exclusive display size is unavailable");
            check(SDL_SetWindowDisplayMode(window_,&closest),"Set exclusive mode");
        }
        if(options.fullscreen!="off")check(SDL_SetWindowFullscreen(window_,options.fullscreen=="desktop" ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN),"Set fullscreen");
        int driver=-1;
        if(options.renderer!="auto") {
            for(int i=0;i<SDL_GetNumRenderDrivers();++i) {
                SDL_RendererInfo info{};check(SDL_GetRenderDriverInfo(i,&info),"Get renderer");
                if(options.renderer==info.name) {driver=i;break;}
            }
            if(driver<0)throw std::runtime_error("Requested renderer is unavailable; use --list-drivers");
        }
        Uint32 flags=options.vsync ? SDL_RENDERER_PRESENTVSYNC : 0;
        if(options.renderer=="auto")flags|=SDL_RENDERER_ACCELERATED;
        renderer_=SDL_CreateRenderer(window_,driver,flags);
        if(!renderer_ && options.renderer=="auto")renderer_=SDL_CreateRenderer(window_,-1,SDL_RENDERER_SOFTWARE);
        if(!renderer_)throw std::runtime_error(std::string("Create renderer: ")+SDL_GetError());
        integer_scale_=options.integer_scale;
        check(SDL_RenderSetLogicalSize(renderer_,640,480),"Set logical display geometry");
        check(SDL_RenderSetIntegerScale(renderer_,options.integer_scale ? SDL_TRUE : SDL_FALSE),"Set integer scaling");
        texture_=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,640,480);
        if(!texture_)throw std::runtime_error(std::string("Create video texture: ")+SDL_GetError());
        check(SDL_SetTextureBlendMode(texture_,SDL_BLENDMODE_NONE),"Set video blending");
        SDL_RendererInfo info{};check(SDL_GetRendererInfo(renderer_,&info),"Get active renderer");
        if(std::string(info.name)=="opengl" || std::string(info.name)=="opengles2")gpu_=std::make_unique<GpuCoverage>(std::string(info.name)=="opengl");
        std::cout<<"Video: driver="<<SDL_GetCurrentVideoDriver()<<" renderer="<<info.name
                 <<" display="<<options.display<<" fullscreen="<<options.fullscreen
                 <<" vsync_requested="<<(options.vsync ? "on" : "off")<<'\n';
    }catch(...) {gpu_.reset();if(texture_)SDL_DestroyTexture(texture_);if(renderer_)SDL_DestroyRenderer(renderer_);if(window_)SDL_DestroyWindow(window_);throw;}
}
Video::~Video() {gpu_.reset();SDL_DestroyTexture(texture_);SDL_DestroyRenderer(renderer_);SDL_DestroyWindow(window_);}
void Video::set_vsync(bool enabled) {
    check(SDL_RenderSetVSync(renderer_,enabled ? 1 : 0),"Change renderer VSync");
}
void Video::present_at(const std::vector<std::uint32_t>& pixels,host::Deadline deadline,std::uint64_t) {
    // SDL presents on its owner; D3D can instead wait on its presentation worker.
    // Both release an image no earlier than the same host-scheduled target.
    std::this_thread::sleep_until(deadline);
    if(pixels.size()!=640*480)throw std::runtime_error("Invalid presentation dimensions");
    upload(pixels,640,480);
    SDL_RenderPresent(renderer_);
}
void Video::present_layers_at(const DisplayLayers& layers,host::Deadline deadline,std::uint64_t) {
    draw_layers(layers);
    std::this_thread::sleep_until(deadline);
    SDL_RenderPresent(renderer_);
}
std::vector<std::uint32_t> Video::readback_layers(const DisplayLayers& layers) {
    draw_layers(layers);return readback();
}
std::vector<std::uint32_t> Video::readback_layers_at(const DisplayLayers& layers,unsigned width,unsigned height) {
    // Exercise the same dimension query and shader against arbitrary target
    // sizes without changing the cabinet's physical display mode.
    if(!gpu_)throw std::runtime_error("GPU target readback requires a GL renderer");
    auto* previous=SDL_GetRenderTarget(renderer_);
    auto* target=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_TARGET,int(width),int(height));
    if(!target)throw std::runtime_error(std::string("Create coverage target: ")+SDL_GetError());
    try {
        check(SDL_SetRenderTarget(renderer_,target),"Set coverage target");
        auto pixels=readback_layers(layers);
        check(SDL_SetRenderTarget(renderer_,previous),"Restore renderer target");
        SDL_DestroyTexture(target);
        // SDL deliberately leaves target readback bottom-up, unlike window
        // readback; the custom shader uses window coordinates in both cases.
        for(unsigned y=0;y<height/2;++y)
            std::swap_ranges(pixels.begin()+y*width,pixels.begin()+(y+1)*width,pixels.begin()+(height-1-y)*width);
        return pixels;
    }catch(...) {SDL_SetRenderTarget(renderer_,previous);SDL_DestroyTexture(target);throw;}
}
void Video::draw_layers(const DisplayLayers& layers) {
    int w=0,h=0;check(SDL_GetRendererOutputSize(renderer_,&w,&h),"Get output size");
    if(w<=0 || h<=0)return;
    auto area=display_viewport(unsigned(w),unsigned(h));
    if(integer_scale_) {
        const unsigned factor=std::max(1u,std::min(unsigned(w)/640,unsigned(h)/480));
        if(factor*640<=unsigned(w) && factor*480<=unsigned(h)) {
            area.width=factor*640;area.height=factor*480;
        }
    }
    if(!area.width || !area.height)return;
    area.x=(unsigned(w)-area.width)/2;area.y=(unsigned(h)-area.height)/2;
    if(gpu_ && area.width>=320 && area.height>=260) {
        check(SDL_SetRenderDrawColor(renderer_,0,0,0,255),"Set letterbox color");
        check(SDL_RenderClear(renderer_),"Clear renderer");check(SDL_RenderFlush(renderer_),"Flush SDL commands");
        gpu_->draw(layers,area,unsigned(h));
        return;
    }
    if(layers.rf_pair)throw std::runtime_error("RF presentation requires a GL/GLES viewport of at least 320x260");
    compositor_.compose(layers,area.width,area.height,composed_);
    upload(composed_,area.width,area.height);
}
void Video::upload(const std::vector<std::uint32_t>& pixels,unsigned width,unsigned height) {
    if(width!=texture_width_ || height!=texture_height_) {
        auto replacement=SDL_CreateTexture(renderer_,SDL_PIXELFORMAT_ARGB8888,SDL_TEXTUREACCESS_STREAMING,int(width),int(height));
        if(!replacement)throw std::runtime_error(std::string("Create display texture: ")+SDL_GetError());
        SDL_DestroyTexture(texture_);texture_=replacement;
        texture_width_=width;texture_height_=height;
        check(SDL_SetTextureBlendMode(texture_,SDL_BLENDMODE_NONE),"Set video blending");
    }
    // Final-resolution pixels are copied 1:1 into the viewport. Keep SDL's
    // 640x480 logical coordinates for controls and existing letterboxing.
    check(SDL_UpdateTexture(texture_,nullptr,pixels.data(),int(width*4)),"Upload frame");
    check(SDL_SetRenderDrawColor(renderer_,0,0,0,255),"Set letterbox color");
    check(SDL_RenderClear(renderer_),"Clear renderer");
    check(SDL_RenderCopy(renderer_,texture_,nullptr,nullptr),"Compose frame");
}
std::vector<std::uint32_t> Video::readback() const {
    int width=0,height=0;check(SDL_GetRendererOutputSize(renderer_,&width,&height),"Get output size");
    std::vector<std::uint32_t> pixels(std::size_t(width)*height);
    // Read the entire drawable, including letterboxing. SDL's software driver
    // otherwise reads only its logical viewport into the start of this buffer.
    float sx=1,sy=1;SDL_RenderGetScale(renderer_,&sx,&sy);
    check(SDL_RenderSetScale(renderer_,1,1),"Set readback scale");
    // Save and restore the viewport in pixels. At fractional scales SDL
    // rounds the logical dimensions returned by SDL_RenderGetViewport.
    SDL_Rect viewport;SDL_RenderGetViewport(renderer_,&viewport);
    const SDL_Rect full{0,0,width,height};
    const auto selected=SDL_RenderSetViewport(renderer_,&full);
    const auto result=selected<0?selected:SDL_RenderReadPixels(renderer_,&full,SDL_PIXELFORMAT_ARGB8888,pixels.data(),width*4);
    const auto restored_viewport=SDL_RenderSetViewport(renderer_,&viewport);
    const auto restored_scale=SDL_RenderSetScale(renderer_,sx,sy);
    check(result,"Read presentation pixels");
    check(restored_viewport,"Restore presentation viewport");
    check(restored_scale,"Restore presentation scale");
    return pixels;
}
std::pair<unsigned,unsigned> Video::output_size() const {
    int width=0,height=0;check(SDL_GetRendererOutputSize(renderer_,&width,&height),"Get output size");
    return {unsigned(width),unsigned(height)};
}

struct Controls::Impl {
    enum class Kind {key,button,axis,hat,mouse_button,mouse_x,mouse_y};
    struct Source {Kind kind;std::string alias;unsigned index=0;int direction=0;bool negated=false;};
    using Chord=std::vector<Source>;
    struct Device {std::string selector;Joy handle{nullptr,SDL_JoystickClose};};
    SDL_Window* window;
    Options options;
    bool focused=false,quit=false,toggle=false,previous_bezel=false;
    std::array<bool,SDL_NUM_SCANCODES> keys{};
    Uint32 mouse_buttons=0;
    std::int64_t mouse_x=0,mouse_y=0;
    std::map<std::string,Device> devices;
    std::array<std::vector<Chord>,15> bindings;
    int volume_direction=0,volume_change=0;
    std::chrono::steady_clock::time_point volume_repeat{};
    struct AbsoluteAxis {std::string alias;unsigned index=0;bool seen=false,optional=false;};
    AbsoluteAxis steering,throttle,drive;
    AbsoluteAxis absolute_axis(const std::string& expression) const {
        if(expression=="none")return {};
        const auto parts=split(expression,':');
        if(parts.size()!=2 || !devices.contains(parts[0]))
            throw std::invalid_argument("Absolute axis requires ALIAS:INDEX or none: "+expression);
        return {parts[0],integer(parts[1]),false};
    }
    std::optional<int> raw_axis(const AbsoluteAxis& axis) const {
        if(axis.alias.empty())return {};
        const auto& device=devices.at(axis.alias).handle;
        if(!device || !SDL_JoystickGetAttached(device.get()) || axis.index>=unsigned(SDL_JoystickNumAxes(device.get())))return {};
        return SDL_JoystickGetAxis(device.get(),int(axis.index));
    }
    void validate_axis(const AbsoluteAxis& axis) const {
        if(axis.alias.empty())return;
        const auto& device=devices.at(axis.alias);
        if(!axis.optional && device.handle && axis.index>=unsigned(SDL_JoystickNumAxes(device.handle.get())) &&
           (axis.alias!="default" || device.selector!="auto" || axis.index!=0))
            throw std::invalid_argument("Absolute axis index unavailable: "+axis.alias+":"+std::to_string(axis.index));
    }
    void refresh(bool initial) {
        for(auto& [alias,device]:devices) {
            if(device.handle && SDL_JoystickGetAttached(device.handle.get()))continue;
            device.handle.reset();const int index=resolve(device.selector);
            if(index<0) {
                if(initial && device.selector!="auto" && device.selector!="none")
                    throw std::runtime_error("Joystick "+alias+" was not found: "+device.selector+"; use --list-devices");
                continue;
            }
            device.handle.reset(SDL_JoystickOpen(index));
            if(!device.handle)throw std::runtime_error(std::string("Open joystick: ")+SDL_GetError());
            std::cout<<"Input: "<<alias<<" = "<<SDL_JoystickName(device.handle.get())<<" instance="<<SDL_JoystickInstanceID(device.handle.get())<<'\n';
        }
        validate_axis(steering);validate_axis(throttle);validate_axis(drive);
    }
    Source source(const std::string& expression) {
        if(!expression.empty() && expression.front()=='!') {
            auto result=source(expression.substr(1));result.negated=!result.negated;return result;
        }
        const auto parts=split(expression,':');
        if(parts.size()==2 && parts[0]=="key") {
            const auto code=SDL_GetScancodeFromName(parts[1].c_str());
            if(code==SDL_SCANCODE_UNKNOWN)throw std::invalid_argument("Unknown key name: "+parts[1]);
            return {Kind::key,"",unsigned(code),0};
        }
        if(parts.size()==2 && (parts[0]=="mouse-x" || parts[0]=="mouse-y")) {
            if(parts[1]!="neg" && parts[1]!="pos")throw std::invalid_argument("Invalid mouse direction: "+expression);
            return {parts[0]=="mouse-x" ? Kind::mouse_x : Kind::mouse_y,"",0,parts[1]=="pos" ? 1 : -1};
        }
        if(parts.size()==2 && parts[0]=="mouse") {
            const auto index=integer(parts[1]);if(index==0 || index>32)throw std::invalid_argument("Mouse button must be 1..32");
            return {Kind::mouse_button,"",index,0};
        }
        if(parts.size()<3 || !devices.contains(parts[1]))throw std::invalid_argument("Unknown source/device: "+expression);
        Source result{Kind::button,parts[1],integer(parts[2]),0};
        if(parts.size()==3 && parts[0]=="button")return result;
        if(parts.size()==4 && parts[0]=="axis" && (parts[3]=="neg" || parts[3]=="pos")) {
            result.kind=Kind::axis;result.direction=parts[3]=="pos" ? 1 : -1;return result;
        }
        if(parts.size()==4 && parts[0]=="hat") {
            result.kind=Kind::hat;
            if(parts[3]=="up")result.direction=SDL_HAT_UP;
            else if(parts[3]=="down")result.direction=SDL_HAT_DOWN;
            else if(parts[3]=="left")result.direction=SDL_HAT_LEFT;
            else if(parts[3]=="right")result.direction=SDL_HAT_RIGHT;
            else throw std::invalid_argument("Invalid hat direction: "+expression);
            return result;
        }
        throw std::invalid_argument("Invalid binding: "+expression);
    }
    bool active(const Source& source) const {
        const bool held=pressed(source);
        return source.negated ? !held : held;
    }
    bool pressed(const Source& source) const {
        switch(source.kind) {
        case Kind::key:return keys[source.index];
        case Kind::mouse_button:return (mouse_buttons&(Uint32(1)<<(source.index-1)))!=0;
        case Kind::mouse_x:return mouse_x*source.direction>=options.mouse_threshold;
        case Kind::mouse_y:return mouse_y*source.direction>=options.mouse_threshold;
        default:break;
        }
        const auto& device=devices.at(source.alias).handle;
        if(!device || !SDL_JoystickGetAttached(device.get()))return false;
        if(source.kind==Kind::button)return source.index<unsigned(SDL_JoystickNumButtons(device.get())) && SDL_JoystickGetButton(device.get(),int(source.index));
        if(source.kind==Kind::hat)return source.index<unsigned(SDL_JoystickNumHats(device.get())) && (SDL_JoystickGetHat(device.get(),int(source.index))&source.direction)!=0;
        if(source.index>=unsigned(SDL_JoystickNumAxes(device.get())))return false;
        const auto value=int(SDL_JoystickGetAxis(device.get(),int(source.index)));
        return value*source.direction>=int(std::ceil(options.axis_threshold*32767));
    }
};
Controls::Controls(SDL_Window* window,const Options& options):p(std::make_unique<Impl>()) {
    p->window=window;p->options=options;p->focused=!window || (SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)!=0;
    p->devices.try_emplace("default",Impl::Device{"auto"});
    std::set<std::string> aliases;
    for(const auto& [alias,selector]:options.joysticks) {
        if(alias.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-")!=std::string::npos || !aliases.insert(alias).second)
            throw std::invalid_argument("Invalid or duplicate joystick alias: "+alias);
        p->devices.insert_or_assign(alias,Impl::Device{selector});
    }
    const std::array<std::string,13> defaults{"Left","Right","Up","Down","Z","1","2","3","Q","W","E","Escape","F1"};
    for(unsigned i=0;i<defaults.size();++i)p->bindings[i].push_back({p->source("key:"+defaults[i])});
    p->steering=p->absolute_axis(options.steering_axis);
    p->throttle=p->absolute_axis(options.throttle_axis);
    if(options.drive_axis=="auto") {
        if(options.throttle_axis=="none" && !p->steering.alias.empty())
            p->drive={p->steering.alias,p->steering.index^1u,false,true};
    } else p->drive=p->absolute_axis(options.drive_axis);
    // Generic raw joystick defaults; named mappings can replace/add any action.
    for(const auto [action,button]:{std::pair{4,0},std::pair{5,2},std::pair{6,3},std::pair{7,4}})
        p->bindings[action].push_back({p->source("button:default:"+std::to_string(button))});
    std::set<unsigned> replaced;
    for(const auto& [action,expression]:options.bindings) {
        const auto found=std::find(action_names.begin(),action_names.end(),action);
        if(found==action_names.end())throw std::invalid_argument("Unknown input action: "+action);
        const auto index=unsigned(found-action_names.begin());
        if(replaced.insert(index).second)p->bindings[index].clear();
        if(expression=="none") {p->bindings[index].clear();continue;}
        Impl::Chord chord;for(const auto& part:split(expression,'&'))chord.push_back(p->source(part));
        p->bindings[index].push_back(std::move(chord));
    }
    p->refresh(true);
    if(options.grab_mouse)check(SDL_SetRelativeMouseMode(SDL_TRUE),"Capture relative mouse input");
}
Controls::~Controls() {if(p->options.grab_mouse)SDL_SetRelativeMouseMode(SDL_FALSE);}
void Controls::pump() {
    SDL_Event event;
    while(SDL_PollEvent(&event)) {
        if(event.type==SDL_QUIT)p->quit=true;
        else if(event.type==SDL_WINDOWEVENT && p->window && event.window.windowID==SDL_GetWindowID(p->window)) {
            if(event.window.event==SDL_WINDOWEVENT_CLOSE)p->quit=true;
            if(event.window.event==SDL_WINDOWEVENT_FOCUS_LOST) {p->focused=false;p->keys.fill(false);p->mouse_buttons=0;p->mouse_x=p->mouse_y=0;p->previous_bezel=false;}
            if(event.window.event==SDL_WINDOWEVENT_FOCUS_GAINED) {
                p->focused=true;const auto* state=SDL_GetKeyboardState(nullptr);
                for(unsigned i=0;i<p->keys.size();++i)p->keys[i]=state[i]!=0;
            }
        } else if((event.type==SDL_KEYDOWN || event.type==SDL_KEYUP) && p->window && event.key.windowID==SDL_GetWindowID(p->window)) {
            const auto code=unsigned(event.key.keysym.scancode);
            if(code<p->keys.size())p->keys[code]=event.type==SDL_KEYDOWN;
        } else if(event.type==SDL_MOUSEBUTTONDOWN || event.type==SDL_MOUSEBUTTONUP) {
            if(p->window && event.button.windowID==SDL_GetWindowID(p->window) && event.button.button>=1 && event.button.button<=32) {
                if(event.type==SDL_MOUSEBUTTONDOWN)p->mouse_buttons|=Uint32(1)<<(event.button.button-1);
                else p->mouse_buttons&=~(Uint32(1)<<(event.button.button-1));
            }
        } else if(event.type==SDL_MOUSEMOTION && p->window && event.motion.windowID==SDL_GetWindowID(p->window)) {
            p->mouse_x=std::clamp(p->mouse_x+event.motion.xrel,std::int64_t(-1000000),std::int64_t(1000000));
            p->mouse_y=std::clamp(p->mouse_y+event.motion.yrel,std::int64_t(-1000000),std::int64_t(1000000));
        } else if(event.type==SDL_JOYDEVICEADDED || event.type==SDL_JOYDEVICEREMOVED)p->refresh(false);
    }
}
Input Controls::sample() {
    std::array<bool,15> state{};
    const bool enabled=p->focused || p->options.background_input;
    if(enabled) {
        SDL_JoystickUpdate();
        for(unsigned i=0;i<state.size();++i)
            for(const auto& chord:p->bindings[i])
                if(std::all_of(chord.begin(),chord.end(),[&](const auto& source){return p->active(source);})) {state[i]=true;break;}
    }
    p->quit|=state[11];p->toggle|=state[12] && !p->previous_bezel;p->previous_bezel=state[12];
    const int direction=int(state[13])-int(state[14]);
    const auto now=std::chrono::steady_clock::now();
    if(direction && (direction!=p->volume_direction || now>=p->volume_repeat)) {
        p->volume_change+=direction*5;
        p->volume_repeat=now+std::chrono::milliseconds(direction!=p->volume_direction ? 400 : 150);
    }
    p->volume_direction=direction;
    p->mouse_x=p->mouse_y=0;
    Input result{state[0],state[1],state[2],state[3],state[4],state[5],state[6],state[7],state[8],state[9],state[10]};
    const auto steering=p->raw_axis(p->steering),throttle=p->raw_axis(p->throttle);
    p->steering.seen|=steering.has_value();p->throttle.seen|=throttle.has_value();
    // A missing/focus-lost absolute device releases immediately. Keyboard-only
    // sessions retain their established ramps; held digital controls override axes.
    if(p->steering.seen && !state[0] && !state[1])
        result.steering_position=enabled && steering ? p->options.steering.position(*steering) : 32;
    if(p->throttle.seen && !state[2])
        result.throttle_position=enabled && throttle ? p->options.throttle.position(*throttle) : 0;
    const auto drive=p->raw_axis(p->drive);p->drive.seen|=drive.has_value();
    if(p->drive.seen) {
        if(!state[2])result.throttle_position=enabled && drive ? p->options.drive.throttle(*drive) : 0;
        result.brake_position=enabled && drive ? p->options.drive.brake_position(*drive) : 0;
    }
    return result;
}
std::string Controls::axis_report() const {
    std::ostringstream out;
    for(const auto& [alias,device]:p->devices)if(device.handle && SDL_JoystickGetAttached(device.handle.get())) {
        out<<alias<<'[';
        for(int i=0;i<SDL_JoystickNumAxes(device.handle.get());++i)out<<(i ? "," : "")<<i<<':'<<SDL_JoystickGetAxis(device.handle.get(),i);
        out<<"] ";
    }
    return out.str();
}
bool Controls::quit_requested() const {return p->quit;}
bool Controls::take_bezel_toggle() {const bool result=p->toggle;p->toggle=false;return result;}

int Controls::take_volume_change() {const int result=p->volume_change;p->volume_change=0;return result;}

namespace {
class Audio final : public SdlAudioOutput {
    SDL_AudioDeviceID device=0;
    unsigned maximum=0, startup=0;
    bool started=false;
    unsigned volume=100;
    std::vector<short> scaled;
    SR_DIAGNOSTIC(std::uint64_t submitted=0,empty=0,waits=0;unsigned resets=0;double wait_ms=0;)
    void wait_below(unsigned bytes) {
        const auto began=std::chrono::steady_clock::now();
        bool waited=false;
        while(SDL_GetQueuedAudioSize(device)>bytes) {
            if(SDL_GetAudioDeviceStatus(device)==SDL_AUDIO_STOPPED)throw std::runtime_error("Audio device disconnected");
            if(std::chrono::steady_clock::now()-began>std::chrono::seconds(2))throw std::runtime_error("SDL audio queue did not drain within two seconds");
            waited=true;SDL_Delay(1);
        }
        SR_DIAGNOSTIC(if(waited){++waits;wait_ms+=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-began).count();})
    }
  public:
    explicit Audio(const Options& options) {
        SDL_AudioSpec desired{},obtained{};desired.freq=48000;desired.format=AUDIO_S16SYS;desired.channels=2;desired.samples=Uint16(options.audio_samples);
        device=SDL_OpenAudioDevice(options.audio_device.empty() ? nullptr : options.audio_device.c_str(),0,&desired,&obtained,0);
        if(!device)throw std::runtime_error(std::string("Open SDL audio device: ")+SDL_GetError());
        if(obtained.freq!=48000 || obtained.format!=AUDIO_S16SYS || obtained.channels!=2) {
            SDL_CloseAudioDevice(device);device=0;throw std::runtime_error("Audio device did not accept 48 kHz stereo signed 16-bit PCM");
        }
        maximum=options.audio_queue_ms*48*4;
        startup=std::min(maximum,unsigned(obtained.samples)*2*4);
        std::cout<<"Audio: driver="<<SDL_GetCurrentAudioDriver()<<" device="<<(options.audio_device.empty() ? "default" : options.audio_device)
                 <<" buffer="<<obtained.samples<<" samples queue="<<options.audio_queue_ms<<" ms\n";
    }
    ~Audio() override {SDL_CloseAudioDevice(device);}
    void set_volume(unsigned percent) override {volume=std::min(percent,100u);}
    void submit(std::span<const short> samples) override {
        if(samples.size()%2 || samples.size()>3204)throw std::invalid_argument("Invalid stereo audio block");
        const auto bytes=unsigned(samples.size_bytes());
        if(bytes>maximum)throw std::runtime_error("Audio block exceeds configured queue capacity");
        if(started)wait_below(maximum-bytes);
        SR_DIAGNOSTIC(if(started && submitted && SDL_GetQueuedAudioSize(device)==0)++empty;)
        // Apply host gain after mixing, leaving emulated audio and audit PCM intact.
        if(volume!=100) {
            scaled.resize(samples.size());
            attenuate_output(samples,scaled,volume);
            samples=scaled;
        }
        check(SDL_QueueAudio(device,samples.data(),bytes),"Queue device audio");
        SR_DIAGNOSTIC(submitted+=samples.size()/2;)
        if(!started && SDL_GetQueuedAudioSize(device)>=startup) {SDL_PauseAudioDevice(device,0);started=true;}
    }
    void silence() override {SDL_ClearQueuedAudio(device);SDL_PauseAudioDevice(device,1);started=false;SR_DIAGNOSTIC(submitted=0;++resets;)}
    void drain() override {
        if(!started && SDL_GetQueuedAudioSize(device)) {SDL_PauseAudioDevice(device,0);started=true;}
        wait_below(0);
    }
#if SR_DIAGNOSTICS
    host::AudioOutputStats stats() const override {
        host::AudioOutputStats result;
        result.submitted_samples=submitted;result.queued_samples=SDL_GetQueuedAudioSize(device)/4;
        // SDL reports its software queue, not the DAC's played-sample position.
        result.position_valid=false;result.resets=resets;result.busy_slot_waits=waits;
        result.busy_slot_wait_ms=wait_ms;result.observed_empty_queue_events=empty;return result;
    }
    std::wstring device_name() const override {return L"SDL playback device";}
#endif
};
}
#ifdef _WIN32
namespace {
// Feed the original Windows quad endpoint instead of folding the two sound
// board buses into the SDL stereo stream. The native output supplies the
// speaker mask, so Windows can map or downmix for the selected endpoint.
class WindowsQuadAudio final : public SdlAudioOutput {
    std::unique_ptr<host::AudioOutput> device=host::make_audio_output();
    unsigned volume=100;
    std::vector<short> scaled;
public:
    WindowsQuadAudio() {std::cout<<"Audio: native WASAPI quad (FL/FR/BL/BR)"<<std::endl;}
    unsigned channels() const override {return device->channels();}
    void set_volume(unsigned percent) override {volume=std::min(percent,100u);}
    void submit(std::span<const short> samples) override {
        if(volume!=100) {
            scaled.resize(samples.size());
            attenuate_output(samples,scaled,volume);
            samples=scaled;
        }
        device->submit(samples);
    }
    void silence() override {device->silence();}
    void drain() override {device->drain();}
#if SR_DIAGNOSTICS
    host::AudioOutputStats stats() const override {return device->stats();}
    std::wstring device_name() const override {return device->device_name();}
#endif
};
}
#endif
std::unique_ptr<SdlAudioOutput> make_sdl_audio(const Options& options,bool windows_quad) {
#ifdef _WIN32
    if(windows_quad)return std::make_unique<WindowsQuadAudio>();
#else
    (void)windows_quad;
#endif
    return std::make_unique<Audio>(options);
}
BezelArtwork load_bezel_artwork(const std::filesystem::path& file) {
    using Surface=std::unique_ptr<SDL_Surface,decltype(&SDL_FreeSurface)>;
    Surface source(SDL_LoadBMP(file.string().c_str()),SDL_FreeSurface);
    if(!source)throw std::runtime_error(std::string("Load cabinet bezel: ")+SDL_GetError());
    if(!valid_bezel_size(unsigned(source->w),unsigned(source->h)))throw std::runtime_error("Cabinet bezel must be 4:3, at most 4096 per side, or legacy 640x520");
    Surface converted(SDL_ConvertSurfaceFormat(source.get(),SDL_PIXELFORMAT_ARGB8888,0),SDL_FreeSurface);
    if(!converted)throw std::runtime_error(std::string("Convert bezel: ")+SDL_GetError());
    check(SDL_LockSurface(converted.get()),"Lock bezel pixels");
    std::vector<std::uint32_t> result(std::size_t(source->w)*source->h);
    for(int y=0;y<source->h;++y)std::memcpy(result.data()+y*source->w,static_cast<const Uint8*>(converted->pixels)+y*converted->pitch,source->w*4);
    SDL_UnlockSurface(converted.get());return bezel_artwork(std::move(result),unsigned(source->w),unsigned(source->h));
}
void Waiter::until(host::Deadline deadline) {std::this_thread::sleep_until(deadline);}
std::vector<std::uint32_t> load_bezel(const std::filesystem::path& file) {
    const auto artwork=load_bezel_artwork(file);
    return diagnostic_bezel(artwork);
}
} // namespace sr::linux_host
