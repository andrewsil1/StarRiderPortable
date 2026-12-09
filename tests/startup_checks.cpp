#include "field_pipeline.hpp"
#include "sound_board.hpp"
#include "rf_presentation.hpp"
#include "startup.hpp"
#include "timing.hpp"
#include <iostream>
#include <stdexcept>

void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main(int argc,char** argv) {try {
    sr::Startup fast(false),normal(true),fallback(false);
    for(unsigned i=0;i<7199;++i) {
        require(fallback.skip_output(false),"Fallback ended early");
        require(!normal.skip_output(false),"Real-time startup discarded output");
    }
    require(!fallback.skip_output(false) && !fallback.skip_output(false),"Fallback failed to restore pacing");
    require(fast.skip_output(false) && !fast.skip_output(true) && !fast.skip_output(false),"Milestone transition must be one-shot");
    const auto epoch=std::chrono::steady_clock::time_point{};
    require(fast.sample_video(epoch),"First startup frame must be visible immediately");
    require(!fast.sample_video(epoch+std::chrono::milliseconds(99)),"Startup video exceeded sampling rate");
    require(fast.sample_video(epoch+std::chrono::milliseconds(100)),"Startup video did not refresh");
    require(fast.sample_video(epoch+std::chrono::seconds(2)) && !fast.sample_video(epoch+std::chrono::seconds(2)),"Delayed previews must not accumulate a catch-up burst");
    if(argc==1)return 0;
    sr::load(argv[1]);sr::use_disc_sync_timing();
    Media media(std::filesystem::path(argv[1])/"video/StarRider_Indexed.mp4",Media::IndexedRf{});
    sr::load_indexed_rf(media);
    sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
    struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
    sr::Startup startup(false);
    sr::FieldPacer pacer;
    unsigned first=0;std::uint64_t samples=0;
    for(unsigned field=1;field<=5100;++field) {
        auto prepared=sr::prepare_field({});samples+=prepared.effects.size();
        require(sound.cycles()==std::uint64_t(field)*400400/12,"Startup altered sound-board time");
        require(samples==(sound.cycles()*48000/2000000),"Startup altered PCM cadence");
        if(startup.skip_output(prepared.startup_ready))continue;
        if(!first) {
            first=field;
            std::cout<<"milestone_nvram_accesses="<<sr::startup_persistent_accesses()<<" pc="<<std::hex<<sr::program_counter()<<std::dec<<std::endl;
            require(prepared.startup_ready,"ROM failed to reach success milestone before fallback");
            const auto now=std::chrono::steady_clock::now();
            const auto scheduled=pacer.schedule(now);
            require(scheduled.primed && scheduled.due==now,"Transition must establish a fresh pacing epoch");
        }
        require(prepared.startup_ready,"ROM milestone did not stay latched");
    }
    require(first>0,"No paced output after startup");
    std::cout<<"ALL SYSTEMS GO first_output_field="<<first<<" samples="<<samples<<'\n';
    sr::load(argv[1]);require(!sr::startup_ready(),"Reload retained stale milestone");
    return 0;
}catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}}
