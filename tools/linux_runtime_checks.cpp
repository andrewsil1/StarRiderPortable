#include <SDL.h>
extern "C" {
#include <libavformat/avformat.h>
#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libswscale/swscale.h>
#include <libswresample/swresample.h>
}
#include <iostream>

int main() {
    bool matching=true;
    const auto check=[&](const char* name,unsigned headers,unsigned runtime) {
        const auto print=[](unsigned v) {
            std::cout<<(v>>16)<<'.'<<((v>>8)&255)<<'.'<<(v&255);
        };
        std::cout<<name<<" headers=";print(headers);
        std::cout<<" runtime=";print(runtime);std::cout<<'\n';
        matching &= headers==runtime;
    };
    check("avformat",LIBAVFORMAT_VERSION_INT,avformat_version());
    check("avcodec",LIBAVCODEC_VERSION_INT,avcodec_version());
    check("avutil",LIBAVUTIL_VERSION_INT,avutil_version());
    check("swscale",LIBSWSCALE_VERSION_INT,swscale_version());
    check("swresample",LIBSWRESAMPLE_VERSION_INT,swresample_version());
    SDL_version sdl{};SDL_GetVersion(&sdl);
    check("SDL2",(SDL_MAJOR_VERSION<<16)|(SDL_MINOR_VERSION<<8)|SDL_PATCHLEVEL,
        (unsigned(sdl.major)<<16)|(unsigned(sdl.minor)<<8)|sdl.patch);
    if(!matching)std::cerr<<"Headers and runtime versions differ; verify the target SDK before deployment.\n";
    return matching ? 0 : 1;
}
