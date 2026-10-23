#include "core.hpp"
#include "frontend.hpp"
#include "media.hpp"
#include "sound_board.hpp"
#include <iostream>
#include <stdexcept>

// Portable integration host: no window, keyboard API, GPU or sound device.
// Decode/mix all requested fields without wall-clock pacing or NVRAM writes.
int main(int argc,char** argv) {
    try {
        if(argc!=3) {std::cerr<<"Usage: starrider_headless ASSETS FIELDS\n";return 2;}
        const auto assets=std::filesystem::path(argv[1]);
        const unsigned fields=std::stoul(argv[2]);
        sr::load(assets); sr::use_disc_sync_timing();
        sr::SoundBoard sound(assets); sr::connect_sound(&sound);
        struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
        const auto file=assets/"video/StarRider_H264.mp4";
        sr::load_disc_data(file);
        Media media(file,false);
        sr::host::VideoSource& video=media;
        sr::host::FieldAudio& audio=media;
        sr::FieldRenderer renderer;
        std::vector<std::uint32_t> pixels;
        std::uint64_t samples=0;
        for(unsigned i=0;i<fields;++i) {
            const auto request=sr::tick({});
            if(!request.redraw)continue;
            if(renderer.needs_background(request))renderer.background(video.frame(request.frame),request);
            if(request.step)video.prefetch_frame(request.frame+request.step);
            renderer.composite(pixels);
            const auto effects=sr::take_sound_audio();
            samples+=audio.audio(request.frame,request.step,false,effects,
                {true,request.transport_enabled,request.seek,unsigned(effects.size())}).size()/2;
        }
        std::cout<<"fields="<<fields<<" frame="<<sr::frame_number()<<" pixels="<<pixels.size()
                 <<" stereo_samples="<<samples<<'\n';
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
