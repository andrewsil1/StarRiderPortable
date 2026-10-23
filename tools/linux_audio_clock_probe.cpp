#include "sdl_host.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <vector>

// Measure the actual production SDL queue's drain clock without board/video
// work. Submit silence so physical-output timing can be checked unobtrusively.
int main(int argc,char** argv){try {
    if(argc!=2)throw std::runtime_error("Usage: audio_clock_probe DRIVER");
    sr::linux_host::Options options;options.video_driver="none";options.audio_driver=argv[1];
    sr::linux_host::Session session(options);
    auto audio=sr::linux_host::make_sdl_audio(options);
    const std::vector<short> silence(960*2);
    const auto began=std::chrono::steady_clock::now();
    for(unsigned n=0;n<500;++n)audio->submit(silence);
    const auto submitted=std::chrono::steady_clock::now();audio->drain();
    const auto done=std::chrono::steady_clock::now();
    const auto wall=std::chrono::duration<double>(done-began).count();
    std::cout<<"driver="<<SDL_GetCurrentAudioDriver()<<" pairs=480000 expected_seconds=10 wall_seconds="<<wall
             <<" pairs_per_second="<<480000/wall<<" submit_seconds="<<std::chrono::duration<double>(submitted-began).count()<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
