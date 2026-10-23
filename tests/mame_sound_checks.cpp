#include "sound_board.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
void check(bool v,const char *message) { if(!v) throw std::runtime_error(message); }
void stalled_write_and_reset(const char *assets) {
    for(bool read_strobe:{false,true}) for(bool reset_pending:{false,true}) {
        sr::SoundBoard s(assets);
        s.reset_line(true);
        s.rom.fill(0x12);
        unsigned char code[]={0x10,0xce,0xd7,0,0x86,99,0xb7,0xc7,0x80,0x20,0xfe};
        if(read_strobe) code[6]=0xb6; // LDA extended: decoder also loads on reads.
        std::copy(std::begin(code),std::end(code),s.rom.begin());
        s.rom[0x1ffe]=0xe0; s.rom[0x1fff]=0;
        s.ptm.write(1,1); s.ptm.write(0,0x83);
        s.ptm.write(2,0); s.ptm.write(3,99); s.ptm.write(0,0x82);
        for(unsigned n=0;n<32;++n) s.fifo[0].load(n);
        s.reset_line(false); s.run(15);
        check(s.pending_write() && s.stats.loads[0]==0,"full-FIFO write must defer without crossing horizon");
        const auto cpu_cycles=s.cpu.cycles();
        if(reset_pending) {
            s.reset_line(true); s.run(20);
            check(!s.pending_write() && s.cpu.cycles()==cpu_cycles && s.fifo[0].count()==0,"reset cancels pending load and holds CPU");
            s.reset_line(false); s.run(20);
            check(s.stats.loads[0]==1,"release runs reset vector and new load once");
        } else {
            s.run(1);
            check(s.pending_write() && s.cpu.cycles()==cpu_cycles,"stretch holds CPU with exact one-cycle peripheral advance");
            s.run(84);
            check(s.pending_write() && s.fifo[0].count()==31 && s.fifo[0].input_busy(),"PD rising does not release a busy input register");
            s.run(100);
            check(!s.pending_write() && s.stats.cycles==200 && s.stats.stalls==185 && s.stats.loads[0]==1,"PD falling ripples the pipeline and commits one pending load");
        }
        check(s.cpu.cycles()+s.stats.stalls+s.held_cycles()==s.stats.cycles,"reset/stretch time accounting");
    }
}
void replay(const char *assets,const char *path) {
    sr::SoundBoard s(assets);
    std::ifstream input(path);
    if(!input) throw std::runtime_error("Cannot open host-write replay");
    std::string line;
    std::uint64_t writes=0,samples=0;
    double peak=0,energy=0;
    auto collect=[&] {
        for(auto sample:s.take_audio()) {
            const double v=(sample[0]+sample[1])*.5;
            peak=std::max(peak,std::abs(v)); energy+=v*v; ++samples;
        }
    };
    while(std::getline(input,line)) {
        std::istringstream row(line); std::uint64_t cycle; unsigned reg,value; char c1,c2;
        if(!(row>>cycle>>c1>>reg>>c2>>value) || c1!=',' || c2!=',' || reg>3 || value>255)
            throw std::runtime_error("Malformed host-write replay row");
        if(cycle<s.stats.cycles) throw std::runtime_error("Host-write replay is not ordered");
        s.run(cycle-s.stats.cycles); collect(); s.host_write(reg,value); ++writes;
    }
    s.run(2000000); collect();
    std::cout << "Host replay writes=" << writes << " cycles=" << s.stats.cycles
        << " cpu_cycles=" << s.cpu.cycles() << " stalls=" << s.stats.stalls
        << " PC=" << std::hex << s.program_counter() << std::dec
        << " loads=" << s.stats.loads[0] << ',' << s.stats.loads[1]
        << " samples=" << samples << " peak=" << peak << " rms=" << std::sqrt(energy/samples) << '\n';
    check(samples==s.stats.cycles*48000/2000000,"host replay rational sample count");
    check(writes>100 && peak>.001 && s.stats.loads[0]>100,"host replay produces commanded output");
}
int main(int argc,char **argv) {
    try {
        if(argc<2) throw std::runtime_error("Assets required");
        sr::SoundBoard sound(argv[1]);
        std::uint64_t bus_hash=14695981039346656037ull;
        sound.bus=[&](std::uint64_t cycle,bool write,unsigned address,unsigned value) {
            for(auto item:{cycle,std::uint64_t(write),std::uint64_t(address),std::uint64_t(value)})
                for(int shift=0;shift<64;shift+=8) { bus_hash^=(item>>shift)&255; bus_hash*=1099511628211ull; }
        };
        sound.run(2000000);
        std::cout << "Boot PC=" << std::hex << sound.program_counter() << std::dec
            << " cycles=" << sound.stats.cycles << " instructions=" << sound.stats.instructions << '\n';
        sound.take_audio();
        sound.diagnostic(); sound.run(6000000);
        auto audio=sound.take_audio();
        double peak=0,energy=0;
        for(auto sample:audio) { peak=std::max(peak,std::abs(double(sample[0]))); energy+=sample[0]*sample[0]; }
        std::cout << "Diagnostic PC=" << std::hex << sound.program_counter() << std::dec
            << " loads=" << sound.stats.loads[0] << ',' << sound.stats.loads[1]
            << " transitions=" << sound.stats.transitions[0] << ',' << sound.stats.transitions[1]
            << " cycles=" << sound.stats.cycles << " cpu_cycles=" << sound.cpu.cycles()
            << " stalls=" << sound.stats.stalls << " samples=" << audio.size()
            << " peak=" << peak << " rms=" << std::sqrt(energy/audio.size())
            << " bus_hash=" << bus_hash << '\n';
        check(sound.stats.cycles==8000000,"exact sound-board horizon");
        check(sound.cpu.cycles()+sound.stats.stalls+sound.held_cycles()==sound.stats.cycles,"CPU/stall/held time accounting");
        check(audio.size()==144000,"48 kHz diagnostic sample count");
        check(sound.stats.loads[0]>100 && sound.stats.loads[1]>100,"ROM diagnostic feeds both DACs");
        check(peak>.001,"ROM diagnostic produces audio");
        sr::SoundBoard chunked(argv[1]);
        std::uint64_t chunk_hash=14695981039346656037ull;
        chunked.bus=[&](std::uint64_t cycle,bool write,unsigned address,unsigned value) {
            for(auto item:{cycle,std::uint64_t(write),std::uint64_t(address),std::uint64_t(value)})
                for(int shift=0;shift<64;shift+=8) { chunk_hash^=(item>>shift)&255; chunk_hash*=1099511628211ull; }
        };
        auto advance=[&](std::uint64_t total) {
            for(unsigned i=0;total;++i) {
                const unsigned blocks[]={1,7,59,113,1009};
                auto n=std::min<std::uint64_t>(total,blocks[i%5]); chunked.run(n); total-=n;
            }
        };
        advance(2000000); chunked.take_audio(); chunked.diagnostic(); advance(6000000);
        check(chunked.take_audio()==audio && chunk_hash==bus_hash,"chunked real-ROM bus/audio equivalence");
        check(chunked.cpu.registers()==sound.cpu.registers() && chunked.ram==sound.ram,"chunked real-ROM CPU/RAM state");
        stalled_write_and_reset(argv[1]);
        std::cout << "Real-ROM chunking and synthetic FIFO stretch/reset checks passed\n";
        if(argc>2) replay(argv[1],argv[2]);
    } catch(const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}

