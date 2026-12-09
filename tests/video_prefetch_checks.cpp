#include "video_prefetch.hpp"
#include <iostream>

int main(int argc,char** argv){try {
    if(argc!=2)throw std::runtime_error("Assets required");
    const auto file=std::filesystem::path(argv[1])/"video/StarRider_Indexed.mp4";
    const auto index=sr::media::read_rf_indexed(file).video_index;
    sr_video::Prefetch worker(file,index,sr::media::RfBundle::width,sr::media::RfBundle::height);
    sr_video::Decoder reference(file,index,sr::media::RfBundle::width,sr::media::RfBundle::height);
    for(int ordinal:{68,71,71,75,75,78,77,77,81,104,68}) {
        const auto expected=reference.frame(ordinal);
        if(worker.frame(ordinal)!=expected)throw std::runtime_error("Prefetch returned a different ordinal/image");
        worker.hint(ordinal+4);
        // A repeated field/pan asks for the current image while that speed-aware
        // prediction may be pending or executing. It still needs the same image.
        if(worker.frame(ordinal)!=expected)throw std::runtime_error("Held frame changed during speculation");
    }
    worker.hint(-1);
    std::cout<<"PASS exact prefetch images through holds, speed changes, backward correction and seek\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
