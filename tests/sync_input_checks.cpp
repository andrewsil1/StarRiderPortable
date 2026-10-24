#include "../src/shared/vgg_sync_inputs.hpp"
#include "../src/shared/vgg_clock.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
void require(bool value,const char *message) { if(!value) throw std::runtime_error(message); }
int main(int argc,char **argv) {
 try {
    using Inputs=sr::VggSyncInputs;
    for(unsigned state=0;state<256;++state)
        require(Inputs::stop_time(std::uint8_t(state))==bool((state&2)&&(state&64)),"STOP TIME pin truth table");
    for(auto wiring:{Inputs::Wiring::Printed,Inputs::Wiring::PhotographedRework}) {
        Inputs input(wiring);input.begin(false);
        auto p=input.drive(false,true);
        require(!p.data&&!p.clear_n&&!p.preset117_n,"Idle asynchronously presets U117 and clears U116");
        p=input.drive(false,false);
        require(!p.data&&p.preset117_n,"Sync assertion alone cannot sample U117 D");
        require(p.clear_n==(wiring==Inputs::Wiring::PhotographedRework),"Rework releases clear before E sampling");
        p=input.drive(true,false);
        require(p.data&&p.clear_n,"E rising samples asserted disc sync");
        p=input.drive(true,true);
        require(!p.data&&!p.clear_n,"Disc sync release asynchronously removes request");
        p=input.drive(true,false);
        require(!p.data,"Sync assertion with E already high is not an E edge");
        input.drive(false,false);p=input.drive(true,false);
        require(p.data,"Next real E rising samples sync");
    }
    require(argc>1,"Supply installed assets; synthetic PROM is not sufficient here");
    std::array<std::uint8_t,32> prom{};
    std::ifstream f(std::filesystem::path(argv[1])/"roms/u114.82s123",std::ios::binary);
    require(bool(f),"Cannot open U114");f.read(reinterpret_cast<char*>(prom.data()),32);
    require(f.gcount()==32&&f.peek()==EOF,"Invalid U114 size");
    for(auto wiring:{Inputs::Wiring::Printed,Inputs::Wiring::PhotographedRework}) {
        Inputs input(wiring);input.begin(false);
        sr::VggClockSequencer actual(prom),reference(prom);
        sr::InhibitQualifier qualifier;qualifier.begin(true);
        actual.begin(4,false,false);reference.begin(4,false,false);
        for(unsigned tick=1;tick<=24000;++tick) {
            auto p=input.drive(actual.e(),true);
            qualifier.drive(!actual.e(),p.data,p.clear_n);
            actual.drive(tick&1,qualifier.level(),Inputs::stop_time(actual.outputs()));
            reference.drive(tick&1,false,false);
            require(actual.outputs()==reference.outputs()&&actual.divider6()==reference.divider6()&&actual.latch_edges()==reference.latch_edges(),"Absent disc sync preserves free-running PROM/divider");
        }
    }
    std::ofstream trace;
    if(argc>2) { trace.open(argv[2]);require(bool(trace),"Cannot open trace");
        trace<<"variant,phase,tick24,hsync_disk_n,e,request,clear_n,stop,inhibit,latch_edges\n"; }
    unsigned cases=0,held=0;
    for(auto wiring:{Inputs::Wiring::Printed,Inputs::Wiring::PhotographedRework})
    for(unsigned phase=0;phase<24;++phase) {
        sr::VggClockSequencer clock(prom);clock.begin(4,false,false);
        sr::InhibitQualifier qualifier;qualifier.begin(true);
        Inputs input(wiring);input.begin(false);
        bool raw=false;
        auto settle=[&](bool h_n) {
            // Zero-delay digital settling. External sync settles at the old
            // oscillator level first; this does not model propagation hazards.
            for(unsigned n=0;n<16;++n) {
                auto old=clock.outputs();auto edges=clock.latch_edges();
                auto iq=qualifier.level();auto sq=input.q117_level();
                auto p=input.drive(clock.e(),h_n);
                qualifier.drive(!clock.e(),p.data,p.clear_n);
                clock.drive(raw,qualifier.level(),Inputs::stop_time(clock.outputs()));
                if(old==clock.outputs()&&edges==clock.latch_edges()&&iq==qualifier.level()&&sq==input.q117_level()) return;
            }
            throw std::runtime_error("Sync/PROM feedback did not settle");
        };
        unsigned assertion=96+phase, release=assertion+120;
        std::uint64_t held_edges=0,release_edges=0;
        for(unsigned tick=1;tick<=release+120;++tick) {
            bool h_n=tick<assertion||tick>=release;
            settle(h_n);raw=tick&1;settle(h_n);
            auto p=input.drive(clock.e(),h_n);
            if(tick==assertion+72) {held_edges=clock.latch_edges();require(qualifier.level(),"Long synthetic sync qualifies hold");++held;}
            if(tick>assertion+72&&tick<release) require(clock.latch_edges()==held_edges,"Sustained sync holds latch/divider");
            if(tick==release) {release_edges=clock.latch_edges();require(!qualifier.level(),"Sync release clears inhibit asynchronously");}
            if(tick==release+120) require(clock.latch_edges()>release_edges+40,"Clock resumes after disc sync");
            if(trace.is_open())trace<<int(wiring)<<','<<phase<<','<<tick<<','<<h_n<<','<<clock.e()<<','<<p.data<<','<<p.clear_n<<','<<Inputs::stop_time(clock.outputs())<<','<<qualifier.level()<<','<<clock.latch_edges()<<'\n';
        }
        ++cases;
    }
    std::cout<<"PASS: 256 STOP states, both wiring variants, U117 async/edge checks, 24000 free-running ticks per variant, "<<cases<<" phase cases, "<<held<<" sustained holds and releases. Synthetic sync only.\n";
    return 0;
 } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
