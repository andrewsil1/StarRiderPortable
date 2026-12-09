#include "rf_manchester_ram.hpp"
#include <iostream>
#include <stdexcept>

int main() {
    try {
        auto require=[](bool ok,const char *why){if(!ok)throw std::runtime_error(why);};
        std::array<sr::media::ManchesterField,2> fields{};
        fields[1].length=3;
        fields[1].bytes={11,22,33};
        fields[1].write_ticks={1,5,9};
        sr::media::RfManchesterRam receiver;
        receiver.begin_field(fields[1],100);
        receiver.board_control(101,10,false,true);
        sr::StateArchive checkpoint;
        receiver.checkpoint(checkpoint,fields);
        const auto snapshot=checkpoint.take();
        auto reloaded_fields=fields;
        fields[1].bytes[1]=99;
        sr::media::RfManchesterRam restored;
        sr::StateArchive restore(snapshot);
        restored.checkpoint(restore,reloaded_fields);
        restore.finish();
        require(restored.next_write()==105 && restored.read(104,0,0xff)==0xff,
                "RF restore lost pending write or capture window");
        restored.board_control(105,11,false,false);
        require(restored.read(105,0,0xff)==11 && restored.read(105,1,0xff)==22 && restored.next_write()==109,
                "RF restore failed to rebind pending writes to the loaded field");
        require(restored.read(109,2,0xff)==33 && restored.next_write()==-1,
                "RF restore did not finish publication in order");
        std::cout<<"Indexed receiver checkpoint and pending-write continuation passed\n";
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
