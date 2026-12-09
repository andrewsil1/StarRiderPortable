#include "core.hpp"
#include "field_pipeline.hpp"
#include "rf_presentation.hpp"
#include "sound_board.hpp"
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv) try {
    if(argc!=3 && argc!=4)throw std::invalid_argument("Usage: starrider_headless ASSETS FIELDS [RF_REPLAY]");
    const auto assets=std::filesystem::path(argv[1]);
    const auto fields=std::stoul(argv[2]);
    Media media(assets/"video/StarRider_Indexed.mp4",Media::IndexedRf{});
    sr::load(assets);
    sr::use_disc_sync_timing();
    sr::load_indexed_rf(media);
    sr::SoundBoard sound(assets);
    sr::connect_sound(&sound);
    struct Disconnect { ~Disconnect(){sr::connect_sound(nullptr);} } disconnect;

    const auto replay=sr::read_rf_replay(argc==4 ? std::filesystem::path(argv[3]) : std::filesystem::path{});
    sr::RfPresentation presentation;
    sr::DisplayCompositor compositor;
    std::vector<std::uint32_t> pixels;
    std::uint64_t samples=0, composed=0;
    for(unsigned i=0;i<fields;++i) {
        const auto field=sr::prepare_field(replay.empty() ? sr::Input{} : sr::rf_replay_input(replay,i));
        const auto& request=field.request;
        if(!request.redraw)continue;
        sr::DisplayLayers layers;
        layers.hide_bezel=true;
        layers.overlay=field.overlay;
        presentation.update(layers,media,sr::rf_scanned_field(),request,i);
        compositor.compose(layers,sr::output_width,sr::output_height,pixels);
        ++composed;
        samples+=media.audio(request.frame,request.step,field.effects,
            {request.transport_enabled,request.seek,unsigned(field.effects.size())}).size()/2;
    }
    std::cout<<"fields="<<fields<<" composed="<<composed<<" frame="<<sr::frame_number()
             <<" pixels="<<pixels.size()<<" stereo_samples="<<samples<<'\n';
} catch(const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
