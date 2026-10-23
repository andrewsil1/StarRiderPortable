#include "core.hpp"
#include "sound_board.hpp"
#include <algorithm>
#include <fstream>
#include <cmath>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <tuple>

// Identical production startup, clock policy and inputs in each arm. No ROM or
// NVRAM patching, decoding, media playback, or wall-clock pacing in this replay.
int main(int argc, char **argv) {
    try {
        if (argc != 7 && argc != 8) throw std::runtime_error(
            "Usage: manchester_probe ASSETS baseline|zero|decoded PACKETS OUTPUT FIELDS straight|steering|gear|attract|follow|replay [INPUTS.bin]");
        const std::string arm=argv[2], scenario=argv[6];
        const unsigned fields=std::stoul(argv[5]);
        const bool published=arm.starts_with("published");
        if (arm!="baseline" && arm!="zero" && arm!="decoded" && !published) throw std::runtime_error("Unknown arm");
        if (scenario!="straight" && scenario!="steering" && scenario!="gear" && scenario!="attract" && scenario!="follow" && scenario!="replay") throw std::runtime_error("Unknown scenario");
        std::vector<unsigned char> replay;
        if(scenario=="replay") {
            if(argc!=8)throw std::runtime_error("Replay requires recorded inputs");
            std::ifstream f(argv[7],std::ios::binary);replay={std::istreambuf_iterator<char>(f),{}};
            if(replay.size()!=fields*2ull)throw std::runtime_error("Recorded input length mismatch");
        } else if(argc!=7)throw std::runtime_error("Unexpected input argument");
        sr::load(argv[1]); sr::use_disc_sync_timing();
        if (arm=="zero") sr::diagnostic_disc_data();
        if (arm=="decoded") sr::diagnostic_disc_data(argv[3]);
        if(published) {
            sr::load_disc_data(std::filesystem::path(argv[1])/"video/StarRider_H264.mp4",
                               arm=="published-neutral"?std::filesystem::path(argv[3]):std::filesystem::path{});
            if(arm=="published-early")sr::diagnostic_disc_publication(-12*24);
            else if(arm=="published-late")sr::diagnostic_disc_publication(3*24);
            else if(arm=="published-prev")sr::diagnostic_disc_publication(0,-1);
            else if(arm=="published-next")sr::diagnostic_disc_publication(0,1);
            else if(arm=="published-swap")sr::diagnostic_disc_publication(0,0,true);
            else if(arm!="published" && arm!="published-neutral")throw std::runtime_error("Unknown publication arm");
        }
        sr::SoundBoard sound(argv[1]); sr::connect_sound(&sound);
        std::ofstream out(argv[4]);
        std::ofstream refs(std::string(argv[4])+".refs.csv");
        std::ofstream state_log(std::string(argv[4])+".state.bin",std::ios::binary);
        std::ofstream events(std::string(argv[4])+".events.csv");
        std::ofstream inputs(std::string(argv[4])+".inputs.bin",std::ios::binary);
        if (!out || !refs || !state_log || !events || !inputs) throw std::runtime_error("Cannot open output");
        events<<"field,event,page,pc,address,value,scratch35,scratch37,scratch42\n";
        unsigned field=0;
        bool sampling=false;
        unsigned copies=0, accepted=0;
        bool geometry=false;
        unsigned scenes=0;
        std::map<int,std::pair<unsigned,int>> scene_groups;
        std::ofstream scene_log(std::string(argv[4])+".scenes.csv");
        scene_log<<"scene,field,frame,step,displacement,expanded,x,y,width,height,type\n";
        sr::trace_blits(std::string(argv[4])+".blits.csv");
        auto event_row=[&](const char *event,int pc,int address,int value) {
            auto word=[](int a){return sr::read_memory(a)*256+sr::read_memory(a+1);};
            events<<field<<','<<event<<','<<sr::read_memory(0xbfff)<<','<<pc<<','<<address<<','<<value
                  <<','<<word(0xa035)<<','<<word(0xa037)<<','<<sr::read_memory(0xa042)<<'\n';
        };
        std::map<std::tuple<std::string,int,int,int>,std::uint64_t> references;
        sr::observe_timing([&](const char *event,int pc,int address,int value,int) {
            if (sampling && std::string(event)=="read" && address==0xcb00 && pc==0x0036) ++copies;
            if (sampling && std::string(event)=="write" && address==0xa144 && pc==0x013e) ++accepted;
            if(sampling && std::string(event)=="read" && pc==0x2b63)geometry=true;
            if(sampling && std::string(event)=="write" &&
               (address==0xa1e6 || address==0xa1e5 || address==0xa1e8 || address==0xa10e))
                event_row("state",pc,address,value);
            if (!sampling || address<0xa13c || address>0xa19f) return;
            ++references[{event,sr::read_memory(0xbfff),pc,address}];
        },true);
        sr::observe_disc_commands([&](int pc,int value) {
            event_row("disc",pc,0xcb82,value);
        });
        out<<"field,frame,step,gate,a101,a1c1,a112,copies,accepted";
        for(int a=0xa12d;a<=0xa146;++a) out<<",r"<<a;
        out<<",ram_hash,vram_hash,mode,digit,error\n";
        float estimated_steer=32,previous_position=320,velocity=0;
        for(field=0;field<fields;++field) {
            sr::Input in;
            if(scenario!="attract") {
                in.coin=(field>=7000 && field<7120)||(field>=7500 && field<7620);
                in.start1=field>=8000 && field<8120;
                in.up=in.turbo=field>8000;
                in.gear=scenario=="gear" && field>8000;
                if(scenario=="steering" && field>=9000) {
                    in.left=(field/600)%2==0;in.right=!in.left;
                    in.down=field%1800>=1200;in.gear=field%2400>=1200;
                }
            }
            if(scenario=="follow" && sr::read_memory(0xa10e)==2) {
                const float position=float(sr::read_memory(0xd004)*256+sr::read_memory(0xd005));
                velocity=.8f*velocity+.2f*(position-previous_position);previous_position=position;
                const float target=std::clamp(32+.12f*(position-320)+3*velocity,0.f,63.f);
                if(target>estimated_steer+.25f)in.right=true;
                else if(target<estimated_steer-.25f)in.left=true;
                else if(std::abs(estimated_steer-32)>.25f)in.left=in.right=true;
            }
            if(scenario=="replay") {
                const unsigned mask=replay[field*2]|(unsigned(replay[field*2+1])<<8);
                in={bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),bool(mask&32),
                    bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
            }
            unsigned mask=0;
            const bool buttons[]={in.left,in.right,in.up,in.down,in.turbo,in.gear,in.start1,in.start2,in.coin,in.test,in.advance,in.reset};
            for(unsigned i=0;i<12;++i)mask|=unsigned(buttons[i])<<i;
            inputs.put(char(mask));inputs.put(char(mask>>8));
            if(in.left)estimated_steer-=.5f;if(in.right)estimated_steer+=.5f;
            if(!in.left && !in.right)estimated_steer+=estimated_steer<32?.5f:estimated_steer>32?-.5f:0;
            estimated_steer=std::clamp(estimated_steer,0.f,63.f);
            sampling=true;
            const auto r=sr::tick(in);
            sampling=false;
            sr::take_sound_audio();
            const int type=sr::read_memory(0xa13c);
            auto &group=scene_groups[type];
            if(geometry && scenes<64 && group.first<8 && (group.first==0 || std::abs(r.frame-group.second)>=32)) {
                std::vector<std::uint32_t> overlay,marker(640*480,0xff010203u);
                sr::composite(overlay,marker);
                const auto path=std::string(argv[4])+".scene"+std::to_string(scenes)+".ppm";
                std::ofstream image(path,std::ios::binary);image<<"P6\n640 480\n255\n";
                for(auto p:overlay){image.put(char(p>>16));image.put(char(p>>8));image.put(char(p));}
                auto word=[](int a){return sr::read_memory(a)*256+sr::read_memory(a+1);};
                scene_log<<scenes<<','<<field<<','<<r.frame<<','<<r.step<<','<<r.displacement<<','<<r.expanded
                         <<','<<word(0xa144)<<','<<sr::read_memory(0xa146)<<','<<word(0xa13d)
                         <<','<<sr::read_memory(0xa140)<<','<<type<<'\n';
                ++scenes;++group.first;group.second=r.frame;
            }
            geometry=false;
            // Full hashes are expensive and do not drive the emulated clocks.
            // Preserve periodic hashes; retain the relevant RAM blocks at every
            // field for identifying outcome state without guessing from seeks.
            sr::DiagnosticState state{};
            if(field%60==0 || field+1==fields) state=sr::diagnostic_state();
            out<<field<<','<<r.frame<<','<<r.step<<','<<sr::read_memory(0xa136)<<','
               <<sr::read_memory(0xa101)<<','<<sr::read_memory(0xa1c1)<<','<<sr::read_memory(0xa112)
               <<','<<copies<<','<<accepted;
            for(int a=0xa12d;a<=0xa146;++a) out<<','<<sr::read_memory(a);
            out<<','<<state.ram_hash<<','<<state.vram_hash<<','<<sr::read_memory(0xa10e)
               <<','<<sr::read_memory(0xaf00)<<','<<sr::read_memory(0xa100)<<'\n';
            // Fixed 640-byte records: A100-A1FF, D000-D07F, A700-A7FF.
            for(auto [first,last]:{std::pair{0xa100,0xa200},std::pair{0xd000,0xd080},std::pair{0xa700,0xa800}})
                for(int a=first;a<last;++a)state_log.put(char(sr::read_memory(a)));
        }
        sr::observe_timing({});
        sr::observe_disc_commands({});
        refs<<"event,bank,pc,address,count\n";
        for(auto &[key,count]:references) {
            const auto &[event,bank,pc,address]=key;
            refs<<event<<','<<bank<<','<<pc<<','<<address<<','<<count<<'\n';
        }
        sr::connect_sound(nullptr);
        std::cout<<arm<<' '<<scenario<<": fields="<<fields<<" copies="<<copies<<" accepted="<<accepted<<'\n';
    } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
