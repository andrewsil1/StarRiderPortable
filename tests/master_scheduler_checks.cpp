#include "core.hpp"
#include "peripheral_timing.hpp"
#include "sound_board.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string>
void require(bool ok,const char *why) { if(!ok) throw std::runtime_error(why); }
std::array<std::uint8_t,32> image(const std::filesystem::path &assets) {
    std::array<std::uint8_t,32> prom{};
    std::ifstream f(assets/"roms/u114.82s123",std::ios::binary);
    f.read(reinterpret_cast<char*>(prom.data()),prom.size());
    require(f.gcount()==32 && f.peek()==EOF,"Read installed clock PROM");
    return prom;
}
void scheduler_checks(const std::array<std::uint8_t,32> &prom) {
    sr::MasterScheduler coarse,fine; fine.pin_inputs(prom,{});
    for(unsigned us=1;us<=10000;++us) {
        auto a=coarse.next();require(a.ticks==24 && a.cpu_edge,"Default nominal cadence");
        for(unsigned n=1;n<=24;++n) {
            auto b=fine.next();
            require(b.cpu_edge==(n==24),"Free PROM E falling edge must match nominal epoch");
        }
        require(fine.ticks()==coarse.ticks() && fine.cpu_edges()==coarse.cpu_edges(),"Free clock batching equivalence");
    }
    sr::RasterClock batched,subtick;batched.diagnostic_capture();subtick.diagnostic_capture();
    for(unsigned n=0;n<50000;++n) {
        batched.advance(1);
        for(unsigned k=0;k<24;++k) subtick.advance_master_ticks(1);
        require(batched.phase()==subtick.phase() && batched.line()==subtick.line() &&
            batched.field_bit()==subtick.field_bit() && batched.end_screen()==subtick.end_screen(),"Elapsed counter equivalence at old sample boundaries");
    }
    unsigned high=0,low=0;
    for(unsigned phase=0;phase<24;++phase) {
        sr::MasterScheduler c;
        // First qualify CI while STOP TIME is low; assert STOP later. The
        // resulting hold can freeze either E level, independently of wall time.
        c.pin_inputs(prom,{{0,true,true,false},{120+phase,true,true,true},{400,false,false,true}});
        while(c.ticks()<200) c.next();
        require(c.inhibited(),"Request must qualify");
        c.e()?++high:++low;
        const auto edges=c.cpu_edges();const auto output=c.outputs();const auto div=c.divider6();
        while(c.ticks()<399) {
            require(!c.next().cpu_edge,"No E falls during sustained hold");
            require(c.cpu_edges()==edges && c.outputs()==output && c.divider6()==div,"Held timing state");
        }
        require(c.ticks()==399,"Elapsed time advances with E held");
        while(c.ticks()<460) c.next();
        require(!c.inhibited() && c.cpu_edges()>edges,"Asynchronous release and resumed CPU opportunities");
    }
    require(high && low,"Exercise both E-high and E-low holds");
    bool rejected=false;
    try {sr::MasterScheduler c;c.pin_inputs(prom,{{2,false,false,false},{1,false,false,false}});} catch(const std::invalid_argument &) {rejected=true;}
    require(rejected,"Reject out-of-order electrical input events");
    std::cout<<"Scheduler: 10000 us free-edge equivalence, 50000 us counter equivalence, "<<high<<" high / "<<low<<" low hold phases passed\n";
}
void core_checks(const std::filesystem::path &assets,bool hold_high) {
    sr::load(assets);sr::use_field_timing(true,true);sr::use_mame_main_cpu();
    sr::SoundBoard sound(assets);sr::connect_sound(&sound);
    sr::diagnostic_capture_counter(0);
    // CI qualifies on the first E fall, then holds through two whole fields.
    // Release occurs at a physical timestamp while no CPU clocks are running.
    if(hold_high) sr::diagnostic_clock_inputs({{0,true,true,false},{132,true,true,true},{900000,false,false,true}});
    else sr::diagnostic_clock_inputs({{0,true,true,true},{900000,false,false,true}});
    unsigned field_edges=0,end_edges=0;bool held_event=false;
    sr::observe_board([&](const sr::BoardTrace &t) {
        const std::string event=t.event;
        if(event=="field_edge") ++field_edges;
        if(event=="end_screen_edge") ++end_edges;
        if((event=="field_edge" || event=="end_screen_edge") && sr::master_time_state().inhibit) held_event=true;
    });
    std::uint64_t samples=0;
    for(unsigned field=1;field<=2;++field) {
        sr::tick({});samples+=sr::take_sound_audio().size();
        const auto t=sr::master_time_state();
        require(t.ticks==std::uint64_t(field)*400400,"Fields finish on physical deadlines while held");
        const unsigned expected=hold_high?5:1;
        require(t.e_opportunities==expected && t.cpu_cycles==expected && t.inhibit && t.e==hold_high,"CPU freezes with E at the requested level");
        require(sound.stats.cycles==t.ticks/12,"Sound uses physical elapsed time, not CPU cycles");
        require(samples==std::uint64_t(field)*48000*1001/60000,"Held-field audio cadence");
    }
    require(field_edges==2 && end_edges>=2 && held_event,"FIELD and ENDSCREEN events continue while CPU held");
    sr::tick({});samples+=sr::take_sound_audio().size();
    const auto t=sr::master_time_state();
    require(t.ticks==1201200 && t.cpu_cycles>1 && !t.inhibit,"Timed async clear resumes production CPU without deadlock");
    require(t.cpu_cycles==t.e_opportunities && sound.stats.cycles==t.ticks/12,"Separate elapsed and CPU counters after resume");
    require(samples==2402,"Three-field audio sample count after release");
    // Five exact physical fields end one third of a sound cycle before
    // sample 4004 completes. It belongs to the following field, not padding.
    for(unsigned field=4;field<=6;++field) {
        sr::tick({});samples+=sr::take_sound_audio().size();
        const auto elapsed=sr::master_time_state().ticks;
        require(samples==(elapsed/12)*48000/2000000,"Audio delivery follows completed sound integration intervals");
    }
    bool rejected=false;try {sr::diagnostic_clock_inputs({});} catch(const std::logic_error &) {rejected=true;}
    require(rejected,"Reject clock reconfiguration during execution");
    sr::observe_board({});sr::connect_sound(nullptr);
    std::cout<<"Core E-"<<(hold_high?"high":"low")<<": two held physical fields, continuing raster/sound/audio, timed release, resumed MAME bus and six-field audio passed; ticks="<<sr::master_time_state().ticks<<" CPU="<<sr::master_time_state().cpu_cycles<<" sound="<<sound.stats.cycles<<'\n';
}
int main(int argc,char **argv) {
    try {
        if(argc<2) {std::cout<<"Installed PROM/core integration not run: assets not configured\n";return 0;}
        scheduler_checks(image(argv[1]));core_checks(argv[1],false);core_checks(argv[1],true);return 0;
    } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
