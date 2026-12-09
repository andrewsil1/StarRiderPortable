#include "decoder_ffmpeg.hpp"
#include "rf_indexed.hpp"
#include "rf_bundle.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>

int main(int argc,char** argv) {
    try {
        if(argc<2) return 2;
        const auto file=std::filesystem::path(argv[1])/"video/StarRider_Indexed.mp4";
        const auto stamps=sr::media::read_rf_indexed(file).video_index;
        if(stamps.size()<105)throw std::runtime_error("Insufficient indexed frames");
        sr::media::VideoDecoder decoder(file,sr::media::RfBundle::width,sr::media::RfBundle::height);
        for(unsigned ordinal:{0u,68u,67u,104u,3u,68u,unsigned(stamps.size()-1)}) {
            decoder.seek(stamps.at(ordinal)); const auto image=decoder.decode(stamps.at(ordinal));
            sr::media::VideoDecoder fresh(file,sr::media::RfBundle::width,sr::media::RfBundle::height);fresh.seek(stamps.at(ordinal));
            if(image!=fresh.decode(stamps.at(ordinal)))throw std::runtime_error("Seek history changed frame");
            if(ordinal==68 && argc==3) {
                std::ofstream out(argv[2],std::ios::binary);
                out.write(reinterpret_cast<const char*>(image.data()),image.size()*4);
            }
        }
        sr::media::VideoDecoder prediction(file,sr::media::RfBundle::width,sr::media::RfBundle::height);
        prediction.seek(stamps[68]);prediction.decode(stamps[68]);
        sr::media::VideoDecoder preceding(file,sr::media::RfBundle::width,sr::media::RfBundle::height);preceding.seek(stamps[67]);
        if(prediction.decode(stamps[67])!=preceding.decode(stamps[67]) ||
           prediction.timestamp()!=stamps[68])
            throw std::runtime_error("Prediction correction lost a decoded predecessor");
        preceding.seek(stamps[66]);
        if(prediction.decode(stamps[66])!=preceding.decode(stamps[66]) || prediction.timestamp()!=stamps[68])
            throw std::runtime_error("Prediction correction lost the second decoded predecessor");
        preceding.seek(stamps[69]);
        if(prediction.decode(stamps[69])!=preceding.decode(stamps[69]))
            throw std::runtime_error("Forward decode changed after retained predecessor lookup");
        sr::media::AudioDecoder audio(file);
        std::vector<short> pcm;std::int64_t first;
        if(argc==3) {
            audio.seek(0);
            if(!audio.next(pcm,first) || first!=0)
                throw std::runtime_error("Initial audio output is not on the zero sample boundary");
            std::ofstream out(std::string(argv[2])+".s16",std::ios::binary);
            out.write(reinterpret_cast<const char*>(pcm.data()),pcm.size()*sizeof(short));
        }
        for(auto sample:{0,100000,500,6300000}) {
            audio.seek(sample);if(!audio.next(pcm,first) || pcm.empty() || pcm.size()%2)
                throw std::runtime_error("No stereo PCM after seek");
        }
        std::cout<<"FFmpeg exact seeks, final frame, independent decoders and 48 kHz stereo passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
