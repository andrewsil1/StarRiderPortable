#include "sdl_host.hpp"
#include <iostream>

void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv) {try {
    using namespace sr::linux_host;
    auto options=parse_options({"--no-config","--test-inputs","--fullscreen","off","--renderer","software","--vsync","off"});
    Session session(options);
    const auto root=std::filesystem::temp_directory_path()/("starrider-bezel-"+std::to_string(SDL_GetPerformanceCounter()));
    std::filesystem::create_directories(root);
    struct Cleanup {std::filesystem::path path;~Cleanup(){std::error_code ec;std::filesystem::remove_all(path,ec);}} cleanup{root};
    for(const auto [w,h]:{std::pair{640,520},std::pair{640,480},std::pair{1440,1080}}) {
        auto* surface=SDL_CreateRGBSurfaceWithFormat(0,w,h,32,SDL_PIXELFORMAT_ARGB8888);
        if(!surface)throw std::runtime_error(SDL_GetError());
        SDL_FillRect(surface,nullptr,SDL_MapRGB(surface->format,30,40,50));
        SDL_Rect opening{w/10,h/10,w*8/10,h*7/10};
        SDL_FillRect(surface,&opening,SDL_MapRGB(surface->format,255,0,255));
        const auto file=root/(w==1440?"frontal-hd.bmp":"frontal.bmp");
        const int saved=SDL_SaveBMP(surface,file.string().c_str());SDL_FreeSurface(surface);
        if(saved)throw std::runtime_error(SDL_GetError());
        const auto loaded=load_bezel_artwork(file);
        require(loaded.width==unsigned(w) && loaded.height==unsigned(h==520?480:h),"BMP dimensions or legacy conversion changed");
    }
    require(sr::preferred_bezel_path(root)==root/"frontal-hd.bmp","HD sibling not selected");
    auto artwork=load_bezel_artwork(argc==2?std::filesystem::path(argv[1]):sr::preferred_bezel_path(root));
    sr::DisplayLayers layers{std::vector<std::uint32_t>(640*480,0xff123456u),{},artwork.pixels,false,artwork.width,artwork.height};
    Video video(options);sr::DisplayCompositor reference;
    for(const auto [w,h]:{std::pair{640,480},std::pair{800,600},std::pair{1024,768},std::pair{1920,1080},std::pair{640,480}}) {
        SDL_SetWindowSize(video.window(),w,h);SDL_PumpEvents();
        const auto [ow,oh]=video.output_size();
        require(ow==unsigned(w) && oh==unsigned(h),"SDL dummy output did not reach the requested size");
        const auto area=sr::display_viewport(ow,oh);
        std::vector<std::uint32_t> expected;reference.compose(layers,area.width,area.height,expected);
        const auto actual=video.readback_layers(layers);
        for(unsigned y=0;y<oh;++y)for(unsigned x=0;x<ow;++x) {
            const auto color=x<area.x || x>=area.x+area.width || y<area.y || y>=area.y+area.height?0xff000000u:
                expected[std::size_t(y-area.y)*area.width+x-area.x];
            if((actual[std::size_t(y)*ow+x]&0xffffffu)!=(color&0xffffffu)) {
                std::cerr<<"size="<<ow<<'x'<<oh<<" x="<<x<<" y="<<y<<" actual="<<std::hex<<actual[std::size_t(y)*ow+x]<<" expected="<<color<<std::dec<<'\n';
                throw std::runtime_error("Software SDL HD readback differs");
            }
        }
        const auto revision=video.bezel_revision();
        for(unsigned repeat=0;repeat<10;++repeat)video.present_layers_at(layers,{},repeat);
        layers.hide_bezel=true;video.present_layers_at(layers,{},0);
        layers.hide_bezel=false;video.present_layers_at(layers,{},0);
        require(video.readback_layers(layers)==actual,"SDL readback changed the next frame at the same size");
        require(video.bezel_revision()==revision,"SDL fixed-size frames or visibility toggles rebuilt bezel");
    }
    std::filesystem::remove(root/"frontal-hd.bmp");
    require(sr::preferred_bezel_path(root)==root/"frontal.bmp","Original fallback not selected");
    std::cout<<"PASS SDL HD/legacy BMP loading, optional artwork selection, software pixels, resizing and warm-cache reuse\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
