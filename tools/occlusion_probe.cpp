#include "core.hpp"
#include "sound_board.hpp"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <string_view>

// Causal rendering check: follow a ROM-authored packet rectangle through its
// queued descriptor to the actual DMA. Snapshot the same VRAM immediately
// before and after that transfer, without changing game state or inputs.
int main(int argc,char **argv) {
    try {
        if(argc!=4)throw std::runtime_error("occlusion_probe ASSETS INPUTS OUTPUT_PREFIX");
        std::ifstream f(argv[2],std::ios::binary);
        const std::vector<unsigned char> inputs{std::istreambuf_iterator<char>(f),{}};
        if(inputs.size()!=36000)throw std::runtime_error("Expected 18000 recorded fields");
        const std::string prefix=argv[3];
        sr::load(argv[1]);sr::use_disc_sync_timing();
        sr::load_disc_data(std::filesystem::path(argv[1])/"video/StarRider_H264.mp4");
        sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
        std::ofstream log(prefix+".csv");
        log<<"case,field,frame,displacement,expanded,control,destination,width,height,cleared_pixels,changed_pixels\n";
        using Descriptor=std::array<unsigned,7>;
        std::map<Descriptor,unsigned> authored;
        std::vector<std::uint32_t> before,after,marker(640*480,0xff010203u);
        bool active=false;
        unsigned field=0,cases=0,descriptors=0,transfers=0,clears=0;
        sr::VideoRequest request{};
        Descriptor selected{};
        struct Saved {unsigned field;int frame;sr::VideoRequest request;Descriptor descriptor;unsigned cleared,changed,area;};
        std::vector<Saved> saved;
        int selected_frame=0;
        auto save=[&](const std::string &name,const auto &image){
            std::ofstream out(prefix+name,std::ios::binary);out<<"P6\n640 480\n255\n";
            for(auto p:image){out.put(char(p>>16));out.put(char(p>>8));out.put(char(p));}
        };
        sr::observe_timing([&](const char *event,int pc,int address,int value,int){
            const std::string_view kind=event;
            if(kind=="write" && pc==0x2bae) {
                const auto y=sr::diagnostic_state().y;
                if(address!=y+40)return;
                auto r=[](int a){return unsigned(sr::read_memory(a));};
                Descriptor d{r(y+33),r(y+34),r(y+35)*256+r(y+36),
                             r(y+37)*256+r(y+38),r(y+39),unsigned(value),r(y+41)};
                if((d[0]&~32u)==18 && d[1]==0 && d[2]==65535 && d[4] && d[5]) {
                    authored[d]=field;++descriptors;
                }
            }
            if(kind=="dma_start") {
                active=false;
                const unsigned solid=sr::read_memory(0xcbb9),source=sr::read_memory(0xcbba)*256+sr::read_memory(0xcbbb);
                const unsigned dest=sr::read_memory(0xcbbc)*256+sr::read_memory(0xcbbd);
                const unsigned width=sr::read_memory(0xcbbe),height=sr::read_memory(0xcbbf);
                for(auto &[d,when]:authored) if(field-when<=4 && solid==d[1] && source==d[2] &&
                    dest==d[3] && width==d[4] && height==d[5]) {
                    selected=d;active=true;selected_frame=sr::frame_number();++transfers;
                    sr::composite(before,marker);break;
                }
            }
            if(kind=="dma_complete" && active) {
                active=false;sr::composite(after,marker);
                unsigned cleared=0,changed=0;
                for(unsigned i=0;i<after.size();++i) {
                    changed+=before[i]!=after[i];
                    cleared+=before[i]!=marker[i] && after[i]==marker[i];
                }
                clears+=cleared>0;
                if(cleared) {
                    const unsigned area=selected[4]*selected[5];
                    unsigned slot=unsigned(saved.size());
                    if(slot==12)slot=unsigned(std::min_element(saved.begin(),saved.end(),
                        [](const auto &a,const auto &b){return a.area<b.area;})-saved.begin());
                    if(saved.size()<12 || area>saved[slot].area) {
                        save(".case"+std::to_string(slot)+".before.ppm",before);
                        save(".case"+std::to_string(slot)+".after.ppm",after);
                        const Saved sample{field,selected_frame,request,selected,cleared,changed,area};
                        if(slot==saved.size())saved.push_back(sample);else saved[slot]=sample;
                    }
                }
            }
        },true);
        for(;field<18000;++field) {
            const unsigned m=inputs[field*2]|unsigned(inputs[field*2+1])<<8;
            const sr::Input in{bool(m&1),bool(m&2),bool(m&4),bool(m&8),bool(m&16),bool(m&32),
                bool(m&64),bool(m&128),bool(m&256),bool(m&512),bool(m&1024),bool(m&2048)};
            request=sr::tick(in);sr::take_sound_audio();
        }
        sr::observe_timing({});sr::connect_sound(nullptr);
        cases=unsigned(saved.size());
        for(unsigned i=0;i<cases;++i) {
            const auto &s=saved[i];const auto &d=s.descriptor;
            log<<i<<','<<s.field<<','<<s.frame<<','<<s.request.displacement<<','<<s.request.expanded
               <<','<<d[0]<<','<<d[3]<<','<<d[4]<<','<<d[5]<<','<<s.cleared<<','<<s.changed<<'\n';
        }
        std::cout<<"Packet descriptors="<<descriptors<<" matched DMA="<<transfers
                 <<" transfers clearing visible graphics="<<clears<<" saved="<<cases<<'\n';
        if(!cases)throw std::runtime_error("No causal occlusion rendering captured");
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
