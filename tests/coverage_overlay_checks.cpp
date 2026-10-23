#include "display_layers.hpp"
#include <chrono>
#include <cmath>
#include <iostream>
#include <stdexcept>

void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main() {try {
    // Exhaust all row phases: integrated coverage is invariant even when the
    // number of partially illuminated destination rows changes.
    for(unsigned height:{240u,480u,768u,1080u}) {
        sr::detail::CoverageAxis axis;axis.reset(260,height);
        std::array<unsigned long long,260> totals{};
        for(const auto& pixel:axis.cells) {
            unsigned total=0;for(auto cell:pixel){total+=cell.weight;totals[cell.index]+=cell.weight;}
            require(total==260,"Destination row coverage has a gap or overlap");
        }
        for(auto total:totals)require(total==height,"Source row weight depends on phase");
    }
    std::array<std::uint8_t,40960> bytes{};
    std::array<sr::detail::OverlayRowState,256> rows{};
    for(auto& row:rows) {row.palette.fill(0xffff00ffu);row.palette[1]=0xffff0000u;}
    // One native white/red stroke, followed by blue under a different row
    // palette. Transparent magenta is intentionally poisonous.
    for(unsigned x=0;x<160;++x)bytes[x*256+60]=0x11;
    for(unsigned x=0;x<160;++x)bytes[x*256+61]=0x11;
    rows[61].palette[1]=0xff0000ffu;
    sr::detail::CoverageOverlay renderer;
    for(auto size:{std::pair{640u,480u},std::pair{1024u,768u},std::pair{80u,60u}}) {
        const auto [w,h]=size;
        std::vector<std::uint32_t> image(std::size_t(w)*h,0xff123456u);
        renderer.composite(image,w,h,bytes.data(),rows.data());
        // Independent continuous interval integral, for every displayed row.
        for(unsigned y=0;y<h;++y) {
            const double lo=double(y)*260/h,hi=double(y+1)*260/h;
            const auto overlap=[&](unsigned source) {return std::max(0.,std::min(hi,double(source+1))-std::max(lo,double(source)))/(hi-lo);};
            const double red=overlap(60),blue=overlap(61),back=1-red-blue;
            const unsigned expected=0xff000000u|(unsigned(std::lround(255*red+18*back))<<16)|
                (unsigned(std::lround(52*back))<<8)|unsigned(std::lround(255*blue+86*back));
            for(unsigned x=0;x<w;++x)for(unsigned shift:{0u,8u,16u})
                require(std::abs(int((image[y*w+x]>>shift)&255)-int((expected>>shift)&255))<=1,
                        "Coverage differs from continuous integral or leaked transparent RGB");
        }
    }
    // Exact full-coverage colors, captured opaque color zero and last row.
    bytes.fill(0);for(auto& row:rows)row.palette[0]=0xff00ff00u;
    rows[100].opaque=true;rows[255].opaque=true;
    std::vector<std::uint32_t> image(1024*768,0xff000000u);
    renderer.composite(image,1024,768,bytes.data(),rows.data());
    require(image[296*1024]==0xff00ff00u,"Opaque color zero lost");
    require(image[754*1024]==0xff00ff00u,"Bottom native row cropped");
    require(image[767*1024]==0xff000000u,"Bottom framing margin lost");
    // Horizontal fractional edge, checked independently of the vertical axis.
    bytes.fill(0);for(auto& row:rows){row.opaque=false;row.palette[1]=0xffffffffu;}
    for(unsigned y=0;y<256;++y)bytes[0*256+y]=0x10;
    image.assign(1024*768,0xff000000u);
    renderer.composite(image,1024,768,bytes.data(),rows.data());
    require(image[100*1024+2]==0xffffffffu && image[100*1024+3]==0xff333333u && image[100*1024+4]==0xff000000u,
            "Horizontal coverage is not 3.2 display pixels");
    sr::DisplayLayers layers{std::vector<std::uint32_t>(640*480,0xff123456u),{},
        std::make_shared<const std::vector<std::uint32_t>>(640*480,0xffff00ffu),false};
    sr::DisplayCompositor display;display.compose(layers,1024,768,image);
    require(image==std::vector<std::uint32_t>(1024*768,0xff123456u),"Transparent bezel key or empty overlay changed background");
    layers.bezel=std::make_shared<const std::vector<std::uint32_t>>(640*480,0xff789abcu);
    display.compose(layers,1024,768,image);require(image[0]==0xff789abcu,"Bezel did not cover the overlay");
    layers.hide_bezel=true;display.compose(layers,640,480,image);require(image[0]==0xff123456u,"Bezel toggle lost");
    // Timing is reported, not asserted: this is a reproducible full-panel load.
    for(auto& row:rows){row.opaque=true;row.palette.fill(0xff789abcu);}
    image.assign(1024*768,0xff123456u);
    const auto begin=std::chrono::steady_clock::now();
    for(unsigned i=0;i<60;++i)renderer.composite(image,1024,768,bytes.data(),rows.data());
    std::cout<<"PASS coverage integrals, all row phases, palettes, opacity, transparency, bottom margin and bezel; full-overlay ms="
        <<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count()/60<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
