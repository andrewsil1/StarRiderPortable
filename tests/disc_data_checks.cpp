#include "disc_data.hpp"
#include <iostream>
#include <stdexcept>

int main() {
    try {
        auto require=[](bool ok,const char *why){if(!ok)throw std::runtime_error(why);};
        sr::DiscData d;
        std::vector<std::uint8_t> data(84*2);
        for(unsigned i=0;i<data.size();++i)data[i]=std::uint8_t(i+1);
        d.load(data);
        d.advance(1,241,128,0);
        require(d.read(3)==0,"Payload published before acquisition");
        d.advance(28*24-1,241,128,0);
        require(d.read(3)==0,"Byte published early");
        d.advance(1,241,128,0);
        require(d.read(3)==1 && d.read(4)==0,"First byte latch");
        // Changing the selected ordinal mid-line cannot tear a latched source.
        d.advance(16*24,241,128,1);
        require(d.read(4)==2 && d.read(5)==0,"Second byte or source tearing");
        d.advance(16*24,241,128,1);
        require(d.read(5)==3,"Third byte latch");
        d.advance(1,241,0,0);d.advance(60*24,241,0,0);
        require(d.read(45)==43 && d.read(47)==45 && d.read(3)==1,"Independent bottom-region acquisition");
        d.advance(1,11,128,1);d.advance(60*24,11,128,1);
        require(d.read(0)==0xf8 && d.read(1)==0 && d.read(2)==1,"Timed picture number");
        d.advance(1,0,0,1);
        require(d.read(3)==1 && d.read(45)==43,"Field edge cleared retained RAM");
        d.advance(1,241,128,1);d.advance(60*24,241,128,1);
        require(d.read(3)==85 && d.read(45)==43,"New top packet overwrote bottom packet");
        d.advance(1,242,128,999);d.advance(60*24,242,128,999);
        require(d.read(6)==0 && d.read(3)==85,"Unavailable media changed retained RAM");
        d.advance(1,243,128,-1);d.advance(60*24,243,128,-1);
        require(d.read(9)==0 && d.read(3)==85,"Negative ordinal invented a packet");
        d.advance(1,241,128,0);
        require(d.read(3)==85,"Reverse selection published before acquisition");
        d.advance(60*24,241,128,0);
        require(d.read(3)==1 && d.read(45)==43,"Reverse selection did not reacquire the earlier packet");
        d.advance(1,0,128,0);d.advance(1,241,128,0);d.advance(60*24,241,128,0);
        require(d.read(3)==1,"Held ordinal changed payload");
        d.advance(1,242,128,1);d.advance(60*24,242,128,1);
        require(d.read(6)==88 && d.read(3)==1,"Seek changed completed bytes instead of the next line");
        // Reads, holds and seeks never trigger a write; the next line does.
        for(unsigned i=0;i<100;++i)require(d.read(3)==1,"Read changed capture RAM");
        d.reset();require(d.read(3)==0 && d.loaded(),"Device reset");
        bool bad=false;try{d.load({1});}catch(const std::runtime_error&){bad=true;}
        require(bad,"Malformed records accepted");
        std::cout<<"Timed bytes, retained RAM, independent fields, latched source, ordinal bounds and reset passed\n";
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
