#include "sdl_host.hpp"
#include "video_background.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>

// Isolate upload + GPU composition from emulation/decoding and VSync. glFinish
// includes actual GPU completion rather than merely timing command submission.
int main(int argc,char** argv) {try {
    std::vector<std::string> args={"--no-config","--test-inputs","--no-audio","--vsync","off","--size","1024x768"};
    args.insert(args.end(),argv+1,argv+argc);
    const auto options=sr::linux_host::parse_options(args);
    sr::linux_host::Session session(options);sr::linux_host::Video video(options);
    using Finish=void (*)();auto finish=reinterpret_cast<Finish>(SDL_GL_GetProcAddress("glFinish"));
    if(!finish)throw std::runtime_error("Missing glFinish");
    using GetString=const unsigned char* (*)(unsigned);
    const auto get_string=reinterpret_cast<GetString>(SDL_GL_GetProcAddress("glGetString"));
    if(get_string)std::cout<<"GPU: "<<get_string(0x1f01)<<" GL: "<<get_string(0x1f02)<<'\n';
    const auto [width,height]=video.output_size();std::cout<<"output="<<width<<'x'<<height<<std::endl;
    auto picture=std::make_shared<std::vector<std::uint32_t>>(760*488);
    for(unsigned y=0;y<488;++y)for(unsigned x=0;x<760;++x)
        (*picture)[y*760+x]=0xff000000u|(((x/7*31+y/11*17)&255)<<16)|(((x*3+y*5)&255)<<8)|(((x/2+y/3)%2)*255);
    for(bool cubic:{false,true})for(bool fresh:{false,true}) {
        sr::DisplayLayers layers;layers.hide_bezel=true;layers.disc_full_gpu=true;layers.disc_expanded=true;
        if(!options.assets.empty() && !options.no_bezel) {
            const auto art=sr::linux_host::load_bezel_artwork(sr::preferred_bezel_path(options.assets/"frontal"));
            layers.bezel=art.pixels;layers.bezel_width=art.width;layers.bezel_height=art.height;layers.hide_bezel=false;
        }
        std::vector<double> times;
        for(unsigned i=0;i<160;++i) {
            if(fresh && i%2==0)picture=std::make_shared<std::vector<std::uint32_t>>(*picture);
            layers.disc_source=cubic?picture:nullptr;layers.disc_displacement=-400-int(i%64);
            sr::video_background(*picture,{0,0,layers.disc_displacement,true,true},layers.background);
            SDL_PumpEvents();const auto begin=std::chrono::steady_clock::now();
            video.present_layers_at(layers,{},i);finish();
            const double ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
            if(i>=20)times.push_back(ms);
        }
        std::sort(times.begin(),times.end());double sum=0;for(auto ms:times)sum+=ms;
        std::cout<<(cubic?"filtered":"current")<<" bezel="<<(layers.hide_bezel?"off":"on")<<" source="<<(fresh?"30Hz":"cached")
                 <<" mean_ms="<<sum/times.size()<<" p50_ms="<<times[times.size()/2]
                 <<" p95_ms="<<times[times.size()*95/100]<<" max_ms="<<times.back()<<std::endl;
    }
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
