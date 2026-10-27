#include "core.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc, char **argv) {
    const auto fixture=std::filesystem::temp_directory_path()/"starrider-manchester-check.bin";
    struct Cleanup { std::filesystem::path p; ~Cleanup(){std::error_code ec;std::filesystem::remove(p,ec);} } cleanup{fixture};
    try {
        if(argc!=2) throw std::runtime_error("Assets required");
        auto require=[](bool condition){if(!condition)throw std::runtime_error("Manchester bus contract failed");};
        {std::ofstream f(fixture,std::ios::binary);for(unsigned i=0;i<42;++i)f.put(char(i*17+3));}
        sr::load(argv[1]);sr::diagnostic_disc_data(fixture);
        // Nonzero, deliberately invalid packet bytes must be exposed unchanged,
        // in both copies, without the compatibility stub's destructive reads.
        for(int pass=0;pass<2;++pass) for(int i=41;i>=0;--i) {
            require(sr::read_memory(0xcb03+i)==((i*17+3)&255));
            require(sr::read_memory(0xcb2d+i)==((i*17+3)&255));
            require(sr::read_memory(0xcb00)==0xf8);
            require(sr::read_memory(0xcb01)==0 && sr::read_memory(0xcb02)==0);
        }
        sr::diagnostic_disc_data();
        for(int a=0xcb03;a<=0xcb56;++a)require(sr::read_memory(a)==0);
        {std::ofstream f(fixture,std::ios::binary);f.put(1);}
        bool rejected=false;
        try{sr::diagnostic_disc_data(fixture);}catch(const std::runtime_error &){rejected=true;}
        require(rejected);
        sr::load(argv[1]);
        require(sr::read_memory(0xcb00)==0xf8); // Reset exposes a coherent zero picture number.
        std::cout<<"Captured payload mirrors, stable reads, coherent frame zero, malformed file rejection and reset passed\n";
    } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}
