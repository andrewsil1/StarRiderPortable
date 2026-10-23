#include "core.hpp"
#include "sound_board.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>

// Effective-address watchpoint: no dependence on opcode/addressing-mode guesses.
// Observation uses the existing Debug bus hook; no production core changes.
int main(int argc, char **argv) {
    try {
        if(argc!=7 && argc!=8) throw std::runtime_error(
            "a141_probe ASSETS OUTPUT FIELDS replay|attract|service INPUTS|- normal|invert [SIDECAR]");
        const unsigned fields=std::stoul(argv[3]);
        const std::string scenario=argv[4], intervention=argv[6];
        if(scenario!="replay" && scenario!="attract" && scenario!="service")
            throw std::runtime_error("Unknown scenario");
        if(intervention!="normal" && intervention!="invert")throw std::runtime_error("Unknown intervention");
        std::vector<unsigned char> inputs;
        if(scenario=="replay") {
            std::ifstream file(argv[5],std::ios::binary);
            inputs={std::istreambuf_iterator<char>(file),{}};
            if(inputs.size()!=fields*2ull)throw std::runtime_error("Input size mismatch");
        }
        sr::load(argv[1]);sr::use_disc_sync_timing();
        sr::load_disc_data(std::filesystem::path(argv[1])/"video/StarRider_H264.mp4",
                           argc==8?std::filesystem::path(argv[7]):std::filesystem::path{});
        sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
        std::ofstream out(argv[2]), events(std::string(argv[2])+".events.csv"),
                      counts(std::string(argv[2])+".counts.csv");
        std::ofstream ram_snapshots(std::string(argv[2])+".ram.bin",std::ios::binary);
        std::ofstream registers(std::string(argv[2])+".registers.csv");
        if(!out || !events || !counts || !ram_snapshots || !registers)throw std::runtime_error("Cannot open output");
        registers<<"field,a,b,x,y,u,s,dp,cc\n";
        events<<"field,tick,ordinal,mode,page,event,pc,value,packet_origin,x,y,u,s,dp\n";
        out<<"field,frame,step,mode,heat,error,pc,a141,ram_without_a141_hash,ram_without_mutated_bytes_hash,vram_hash,audio_hash,samples\n";
        std::map<std::tuple<std::string,int,int,bool>,std::uint64_t> totals;
        unsigned field=0;
        unsigned last_packet_value=0;
        std::uint64_t audio_hash=1469598103934665603ull, total_samples=0, injections=0;
        bool packet_origin=false, changing=false, cpu_sampling=false;
        sr::observe_timing([&](const char *event,int pc,int address,int value,int) {
            if(!cpu_sampling || address!=0xa141 || changing ||
               (std::string_view(event)!="read" && std::string_view(event)!="write"))return;
            const bool writing=std::string_view(event)=="write";
            // The existing write observer runs before the RAM store. Attribute
            // that transaction here; inject the counterfactual at field end.
            if(writing)packet_origin=pc==0x016b && sr::read_memory(0xbfff)==0;
            if(writing && packet_origin)last_packet_value=unsigned(value);
            const int page=sr::read_memory(0xbfff);
            ++totals[{event,page,pc,packet_origin}];
            const auto state=writing?sr::DiagnosticState{}:sr::diagnostic_state();
            events<<field<<','<<sr::master_time_state().ticks<<','<<sr::frame_number()<<','
                  <<sr::read_memory(0xa10e)<<','<<page<<','<<event<<','<<pc<<','<<value<<','
                  <<packet_origin<<','<<state.x<<','<<state.y<<','<<state.u<<','<<state.s<<','<<state.dp<<'\n';
        },true);
        for(;field<fields;++field) {
            sr::Input in;
            if(scenario=="replay") {
                const unsigned mask=inputs[field*2]|(unsigned(inputs[field*2+1])<<8);
                in={bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),bool(mask&32),
                    bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
            } else if(scenario=="service") {
                in.test=field==6000;
                in.advance=field>=6600 && field%600<2;
                // Keep the advance pulse separate from the enter/exit switch.
            }
            cpu_sampling=true;
            const auto video=sr::tick(in);
            cpu_sampling=false;
            auto audio=sr::take_sound_audio();
            const auto *audio_bytes=reinterpret_cast<const unsigned char *>(audio.data());
            for(std::size_t n=0;n<audio.size()*sizeof(audio[0]);++n)
                audio_hash=(audio_hash^audio_bytes[n])*1099511628211ull;
            total_samples+=audio.size();
            if(intervention=="invert" && packet_origin) {
                changing=true;
                sr::write_memory(0xa141,last_packet_value^255);
                changing=false;
                ++injections;
            }
            if(field%60==0 || field+1==fields) {
                auto hash=1469598103934665603ull;
                auto mutated_hash=hash;
                // The only excluded byte is the intentional counterfactual.
                for(unsigned a=0xa000;a<0xc000;++a) {
                    const auto value=unsigned(sr::read_memory(a));
                    ram_snapshots.put(static_cast<char>(value));
                    if(a==0xa141)continue;
                    hash=(hash^value)*1099511628211ull;
                    // Optional payload counterfactual also changes the copied
                    // p11 and checksum-balancing p41, but no other RAM bytes.
                    if(a!=0xa180 && a!=0xa19e)
                        mutated_hash=(mutated_hash^value)*1099511628211ull;
                }
                const auto state=sr::diagnostic_state();
                registers<<field<<','<<state.a<<','<<state.b<<','<<state.x<<','<<state.y<<','
                         <<state.u<<','<<state.s<<','<<state.dp<<','<<state.flags<<'\n';
                out<<field<<','<<video.frame<<','<<video.step<<','<<sr::read_memory(0xa10e)<<','
                   <<sr::read_memory(0xa1e9)<<','<<sr::read_memory(0xa112)<<','<<sr::program_counter()<<','
                   <<sr::read_memory(0xa141)<<','<<hash<<','<<mutated_hash<<','<<state.vram_hash<<','<<audio_hash<<','<<total_samples<<'\n';
            }
        }
        sr::observe_timing({});sr::connect_sound(nullptr);
        counts<<"event,page,pc,packet_origin,count\n";
        for(const auto &[key,n]:totals) {
            const auto &[event,page,pc,origin]=key;
            counts<<event<<','<<page<<','<<pc<<','<<origin<<','<<n<<'\n';
        }
        std::cout<<"Completed "<<fields<<" fields: "<<scenario<<' '<<intervention
                 <<"; injections="<<injections<<"; cumulative_samples="<<total_samples<<'\n';
    } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
