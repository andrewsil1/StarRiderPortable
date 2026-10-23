#include "disc_data.hpp"
#include <fstream>
#include <iostream>
#include <iterator>

int main(int argc,char **argv) {
    const auto temp=std::filesystem::temp_directory_path()/"starrider-disc-data-file-check.biphase";
    const auto wrong_video=std::filesystem::temp_directory_path()/"starrider-disc-data-file-check.video";
    struct Cleanup {std::filesystem::path a,b;~Cleanup(){std::error_code ec;std::filesystem::remove(a,ec);std::filesystem::remove(b,ec);}} cleanup{temp,wrong_video};
    try {
        if(argc!=2)throw std::runtime_error("Assets required");
        const auto video=std::filesystem::path(argv[1])/"video/StarRider_H264.mp4";
        const auto sidecar=std::filesystem::path(video).concat(".biphase");
        const auto loaded=sr::load_disc_packets(sidecar,video);
        if(loaded.empty() || loaded.size()%84)throw std::runtime_error("Verified records missing");
        std::ifstream f(sidecar,std::ios::binary);
        std::vector<char> bytes{std::istreambuf_iterator<char>(f),{}};
        auto write=[&]{std::ofstream o(temp,std::ios::binary);o.write(bytes.data(),bytes.size());};
        auto rejected=[&](const auto &media,const char *why){
            try{sr::load_disc_packets(temp,media);}catch(const std::runtime_error&){return;}
            throw std::runtime_error(why);
        };
        bytes.back()^=1;write();rejected(video,"Corrupt payload accepted");bytes.back()^=1;
        bytes[0]^=1;write();rejected(video,"Invalid version accepted");bytes[0]^=1;
        bytes.pop_back();write();rejected(video,"Truncated records accepted");
        bytes.push_back(char(loaded.back()));write();
        {std::ofstream o(wrong_video,std::ios::binary);o<<"different media";}
        rejected(wrong_video,"Mismatched video accepted");
        std::cout<<"Verified records, payload integrity, version, length and media binding passed\n";
    }catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}
}
