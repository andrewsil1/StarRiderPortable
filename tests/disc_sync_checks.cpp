#include "core.hpp"
#include "disc_sync.hpp"
#include "sound_board.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
void require(bool ok,const char* message) {if(!ok)throw std::runtime_error(message);}
int main(int argc,char**argv) {try {
    require(argc>1,"Assets required");
    std::array<std::uint8_t,32> prom{};
    std::ifstream f(std::filesystem::path(argv[1])/"roms/u114.82s123",std::ios::binary);
    f.read(reinterpret_cast<char*>(prom.data()),32);require(f.gcount()==32,"Installed PROM required");
    unsigned cases=0;
    // Compare every sampled pin, not just E counts or field-end totals. Cross
    // startup, cache-loop wrap and phase-shifted source boundaries repeatedly.
    for(unsigned profile=0;profile<3;++profile) for(unsigned phase:{0u,23u,400399u})
    for(auto wiring:{sr::VggSyncInputs::Wiring::Printed,sr::VggSyncInputs::Wiring::PhotographedRework}) {
        sr::DiscSyncWaveform wave(profile,phase);
        sr::MasterScheduler reference,cached;
        reference.sync_inputs(prom,wiring,wave);cached.sync_inputs(prom,wiring,wave);
        cached.cache_periodic_sync(sr::disc_sync_data::period);
        require(cached.cached(),"Selected periodic source must close its complete electrical state");
        for(unsigned tick=0;tick<3*sr::disc_sync_data::period;++tick) {
            const auto a=reference.next(),b=cached.next();
            const auto x=reference.sync_state(),y=cached.sync_state();
            require(a.ticks==b.ticks && a.cpu_edge==b.cpu_edge && reference.cpu_edges()==cached.cpu_edges() &&
                reference.outputs()==cached.outputs() && reference.divider6()==cached.divider6() &&
                reference.inhibited()==cached.inhibited() && reference.e()==cached.e() &&
                x.h_n==y.h_n && x.q117==y.q117 && x.request==y.request && x.clear_n==y.clear_n &&
                x.stop==y.stop && x.q==y.q,"Cached electrical pins differ from tick reference");
        }
        sr::MasterScheduler batched;batched.sync_inputs(prom,wiring,wave);
        batched.cache_periodic_sync(sr::disc_sync_data::period);
        sr::MasterScheduler single;single.sync_inputs(prom,wiring,wave);
        unsigned iteration=0;
        while(batched.ticks()<3*sr::disc_sync_data::period) {
            // Exercise arbitrary horizons, the capped-distance boundary and
            // long-request fallback as well as production sound deadlines.
            constexpr unsigned limits[]={1,2,7,12,23,24,127,254,255,256,1000};
            const auto limit=(iteration++%2)?limits[(iteration/2)%std::size(limits)]:unsigned(12-batched.ticks()%12);
            const auto step=batched.next(limit);
            for(unsigned n=1;n<=step.ticks;++n) {
                const auto edge=single.next().cpu_edge;
                require(!edge || n==step.ticks,"Batch crossed a CPU edge");
                if(n==step.ticks) require(edge==step.cpu_edge,"Batched edge differs");
            }
            const auto x=single.sync_state(),y=batched.sync_state();
            require(single.ticks()==batched.ticks() && single.cpu_edges()==batched.cpu_edges() &&
                single.outputs()==batched.outputs() && single.inhibited()==batched.inhibited() &&
                single.divider6()==batched.divider6() && single.e()==batched.e() &&
                x.h_n==y.h_n && x.q117==y.q117 && x.request==y.request && x.clear_n==y.clear_n &&
                x.stop==y.stop && x.q==y.q,"Batched endpoint differs");
        }
    }
    for(unsigned profile=0;profile<3;++profile) for(unsigned phase=0;phase<24;++phase)
    for(auto wiring:{sr::VggSyncInputs::Wiring::Printed,sr::VggSyncInputs::Wiring::PhotographedRework}) {
        sr::DiscSyncWaveform wave(profile,phase);
        sr::MasterScheduler scheduler;scheduler.sync_inputs(prom,wiring,wave);
        unsigned pulses=0,current=0,longest=0,held=0;bool previous=wave(0);
        while(scheduler.ticks()<sr::disc_sync_data::period) {
            scheduler.next();const auto t=scheduler.ticks();const bool level=wave(t);
            require(level==wave(t+sr::disc_sync_data::period),"Exact two-field periodicity");
            pulses+=previous&&!level;previous=level;
            if(scheduler.inhibited()) {++held;++current;longest=std::max(longest,current);}
            else current=0;
        }
        require(pulses==543,"507 ordinary and 36 vertical-interval Hn assertions");
        require(held>0 && longest<24*20,"Analog sync must generate bounded holds and release");
        require(scheduler.cpu_edges()>25000 && scheduler.cpu_edges()<33367,"Physical clock must continue while reducing CPU opportunities");
        ++cases;
    }
    // Exercise the SAME policy used by normal frontend startup, including
    // main CPU, capture counter, sound time and actual installed clock PROM.
    sr::load(argv[1]);sr::use_disc_sync_timing();
    sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
    std::uint64_t samples=0;
    for(unsigned field=1;field<=6;++field) {
        require(sr::tick({}).redraw,"Every physical field must return");
        samples+=sr::take_sound_audio().size();const auto time=sr::master_time_state();
        require(time.pin_mode && time.ticks==std::uint64_t(field)*400400,"Production policy uses the physical pin scheduler");
        require(sound.stats.cycles==time.ticks/12,"Sound continues on physical time through holds");
        require(samples==(time.ticks/12)*48000/2000000,"Audio integration follows elapsed sound cycles");
        require(time.cpu_cycles==time.e_opportunities && time.cpu_cycles<time.ticks/24,"Default inhibition affects actual MAME CPU execution");
        require(sr::timing_state().halt_cycles==0,"VGG DMA must not reintroduce CPU-wide HALT");
    }
    sr::connect_sound(nullptr);
    std::cout<<"PASS "<<cases<<" analog waveform/phase/wiring cases; default-policy CPU/raster/sound/audio integration\n";
    return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
