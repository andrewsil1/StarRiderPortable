#include "sdl_host.hpp"
#include <chrono>
#include <iostream>
#include <fstream>

int main(int argc,char** argv) {try {
    std::vector<std::string> args={"--no-config","--test-inputs","--no-audio","--vsync","off"};
    args.insert(args.end(),argv+1,argv+argc);
    auto options=sr::linux_host::parse_options(args);
    sr::linux_host::Session session(options);sr::linux_host::Video video(options);
    for(unsigned i=0;i<20;++i) {
        SDL_PumpEvents();video.present_at(std::vector<std::uint32_t>(640*480,0xff000000u),{},i);SDL_Delay(10);
    }
    sr::DisplayLayers layers;layers.background.resize(640*480);
    for(unsigned i=0;i<layers.background.size();++i)layers.background[i]=0xff000000u|((i*73)&0xffffffu);
    auto frame=std::make_shared<std::vector<std::uint32_t>>(1440*1080,0xffff00ffu);
    for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1440;++x)
        if(x<19 || y<13 || x>=1417 || y>=1035 || (y>740 && x%71==0))
            (*frame)[y*1440+x]=0xff000000u|((x*83+y*137)&0x00fffffeu);
    layers.bezel=frame;layers.bezel_width=1440;layers.bezel_height=1080;
    std::array<std::uint8_t,40960> bytes{};std::array<std::uint32_t,16> palette{};
    sr::DisplayCompositor reference;
    for(unsigned test=0;test<4;++test) {
        sr::detail::OverlayScanout scan;
        for(unsigned y=0;y<256;++y) {
            for(unsigned x=0;x<160;++x)bytes[x*256+y]=test==0?0:std::uint8_t(test==1?(y==60?0x11:0):(x*37+y*53));
            for(unsigned i=0;i<16;++i)palette[i]=0xff000000u|((y*83253+i*57891)&0xffffffu);
            palette[0]=0xffff00ffu;if(test==1)palette[1]=0xffffffffu;
            scan.advance(y,bytes.data(),palette.data(),test==3 && y%5==0);
        }
        layers.overlay=scan.snapshot();layers.hide_bezel=test==3;
        for(auto size:{video.output_size(),std::pair{640u,480u},std::pair{800u,600u},std::pair{853u,641u},std::pair{1280u,768u},std::pair{1024u,900u},std::pair{1440u,1080u},std::pair{1920u,1080u}}) {
        const auto [w,h]=size;
        const auto actual=size==video.output_size()?video.readback_layers(layers):video.readback_layers_at(layers,w,h);
        if(actual.size()!=std::size_t(w)*h)throw std::runtime_error("Output resized during GPU test");
        auto area=sr::display_viewport(w,h);std::vector<std::uint32_t> expected;
        reference.compose(layers,area.width,area.height,expected);
        unsigned maximum=0,bad=0;
        for(unsigned y=0;y<unsigned(h);++y)for(unsigned x=0;x<unsigned(w);++x) {
            const auto target=x<area.x || y<area.y || x>=area.x+area.width || y>=area.y+area.height?0xff000000u:
                expected[(y-area.y)*area.width+x-area.x];
            for(unsigned shift:{0u,8u,16u}) {
                const auto difference=unsigned(std::abs(int((actual[y*w+x]>>shift)&255)-int((target>>shift)&255)));
                // GLES texture interpolation has finite subtexel precision;
                // two axes plus framebuffer rounding can differ by 3/255.
                maximum=std::max(maximum,difference);if(difference>3)++bad;
                if(difference>3 && bad<6)std::cout<<"difference x="<<x<<" y="<<y<<" shift="<<shift<<" actual="<<((actual[y*w+x]>>shift)&255)<<" expected="<<((target>>shift)&255)<<'\n';
            }
        }
        std::cout<<"case="<<test<<" output="<<w<<'x'<<h<<" max_channel_error="<<maximum<<" out_of_tolerance="<<bad<<std::endl;
        if(bad)throw std::runtime_error("GPU coverage differs from CPU area reference");
        const auto revision=video.bezel_revision();
        for(unsigned repeat=0;repeat<3;++repeat) {
            if(size==video.output_size())video.readback_layers(layers);
            else video.readback_layers_at(layers,w,h);
        }
        if(video.bezel_revision()!=revision)throw std::runtime_error("Unchanged SDL viewport rescaled bezel");
        }
    }
    // In the main crop this stripe spans exactly x=160..319 at 640x480.
    // Alternating columns expose a different horizontal phase in either mode.
    sr::DisplayLayers indexed;
    indexed.hide_bezel=true;
    indexed.rf_pair=sr::RfDisplayPair{{sr::RfDisplayField{320,true,true},
                                      sr::RfDisplayField{320,false,true}}};
    auto disc=std::make_shared<std::vector<std::uint32_t>>(720*524);
    for(unsigned i=0;i<disc->size();++i)(*disc)[i]=(i&1)?0xffffffffu:0xff000000u;
    indexed.disc_source=disc;
    bytes.fill(0);
    for(unsigned x=37;x<76;++x)bytes[x*256+180]=0x11;
    palette[1]=0xff00ffffu;
    sr::detail::OverlayScanout scan;
    scan.advance(180,bytes.data(),palette.data(),false);
    indexed.overlay=scan.snapshot();
    auto check_indexed=[&](unsigned width,unsigned height,sr::ForegroundFilter filter) {
        indexed.foreground=filter;
        const auto actual=video.readback_layers_at(indexed,width,height);
        std::vector<std::uint32_t> expected;
        reference.compose(indexed,width,height,expected);
        if(actual.size()!=expected.size())throw std::runtime_error("Indexed GPU readback dimensions");
        for(unsigned i=0;i<actual.size();++i)for(unsigned shift:{0u,8u,16u})
            if(std::abs(int((actual[i]>>shift)&255)-int((expected[i]>>shift)&255))>3)
                throw std::runtime_error("Indexed GPU registration differs at pixel "+std::to_string(i));
    };
    check_indexed(640,480,{});
    check_indexed(1024,768,{});
    check_indexed(640,480,{true,0,.6f});
    check_indexed(640,480,{true,.8f,0});
    check_indexed(640,480,{false});
    // The curved shoulder must uncover both ends of a centered top stripe.
    indexed.hide_bezel=false;
    indexed.bezel=std::make_shared<std::vector<std::uint32_t>>(640*480,0xff000000u);
    for(unsigned x=36;x<116;++x)bytes[x*256+16]=0x11;
    scan.reset();
    scan.advance(16,bytes.data(),palette.data(),false);
    indexed.overlay=scan.snapshot();
    const auto framed=video.readback_layers_at(indexed,640,480);
    for(unsigned x:{156u,483u})
        if((framed.at(x)&0xffffffu)!=(palette[1]&0xffffffu))
            throw std::runtime_error("Main opening clips the first line");
    // A/B includes actual driver submission and compositor waits. Same native
    // textures and full-screen dimensions; no game state or NVRAM is touched.
    std::vector<std::uint32_t> legacy;
    layers.hide_bezel=false;
    layers.overlay.composite(legacy,layers.background);
    std::ofstream results("/tmp/starrider-coverage-ab.csv");results<<"method,frame,present_ms\n";
    for(unsigned block=0;block<4;++block) {
        const bool gpu=block%2;
        for(unsigned i=0;i<180;++i) {
            const auto begin=std::chrono::steady_clock::now();
            if(gpu)video.present_layers_at(layers,{},i);else video.present_at(legacy,{},i);
            SDL_PumpEvents();
            const double elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
            if(i>=30)results<<(gpu?"coverage":"legacy")<<','<<block*180+i<<','<<elapsed<<'\n';
        }
    }
    std::cout<<"PASS GPU/reference readbacks; A/B timings in /tmp/starrider-coverage-ab.csv\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
