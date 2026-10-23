#include "core.hpp"
#include "sound_board.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

int main(int argc,char **argv) {
    try {
        if(argc!=5) throw std::runtime_error("publication_probe ASSETS PACKETS OUTPUT FIELDS");
        sr::load(argv[1]); sr::use_disc_sync_timing();
        if(std::string_view(argv[2])=="published")
            sr::load_disc_data(std::filesystem::path(argv[1])/"video/StarRider_H264.mp4");
        else sr::diagnostic_disc_data(argv[2]);
        sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
        std::ofstream out(argv[3]);
        out<<"tick,field,ordinal,pc,address,value,count\n";
        unsigned field=0;
        sr::observe_timing([&](const char *event,int pc,int address,int value,int count){
            if(std::string_view(event)=="read" && address>=0xcb00 && address<0xcb80)
                out<<sr::master_time_state().ticks<<','<<field<<','<<sr::frame_number()<<','
                   <<pc<<','<<address<<','<<value<<','<<count<<'\n';
        },true);
        for(;field<std::stoul(argv[4]);++field) {
            sr::Input in;
            in.coin=(field>=7000&&field<7120)||(field>=7500&&field<7620);
            in.start1=field>=8000&&field<8120; in.up=in.turbo=field>8000;
            sr::tick(in);sr::take_sound_audio();
        }
        sr::observe_timing({});sr::connect_sound(nullptr);
    } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
