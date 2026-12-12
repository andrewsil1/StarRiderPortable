#include "bezel.hpp"
#include "display_layers.hpp"
#include "sha256.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
void require(bool value,const char* message) { if(!value) throw std::runtime_error(message); }
void check_foreground_filter() {
    // A red corner on an opaque blue disc. Its two boundaries are exactly
    // on x=312 and y=120, so each adjacent output pixel spans half a cell.
    sr::DisplayLayers layers;
    layers.hide_bezel=true;
    layers.disc_source=std::make_shared<std::vector<std::uint32_t>>(720*524,0xff0000ffu);
    layers.rf_pair=sr::RfDisplayPair{{sr::RfDisplayField{320,true,true},sr::RfDisplayField{320,true,true}}};
    std::array<std::uint8_t,sr::detail::vgg_pixel_bytes> bytes{};
    std::array<std::uint32_t,16> palette{};
    palette[0]=0xff00ff00u; // A transparent palette entry must contribute no green.
    palette[1]=0xffff0000u;
    sr::detail::OverlayScanout scan;
    for(unsigned y=76;y<=180;++y) {
        for(unsigned x=76;x<160;++x)bytes[x*256+y]=0x11;
        scan.advance(y,bytes.data(),palette.data(),false);
    }
    layers.overlay=scan.snapshot();
    sr::DisplayCompositor compositor;
    std::vector<std::uint32_t> image;
    auto render=[&](sr::ForegroundFilter filter) {
        layers.foreground=filter;
        compositor.compose(layers,624,480,image);
    };
    // Independently integrate the Gaussian step response over the pixel.
    auto edge=[](double sigma) {
        double sum=0;
        for(int i=0;i<1024;++i)sum+=.5*std::erfc((i+.5)/2048/(sigma*std::sqrt(2.)));
        return sum/1024;
    };
    auto color=[&](unsigned x,unsigned y,double red) {
        const auto pixel=image[y*624+x];
        require(std::abs(int((pixel>>16)&255)-255*red)<2 && !(pixel&0xff00) &&
                std::abs(int(pixel&255)-255*(1-red))<2,"Foreground Gaussian color or opacity");
    };
    render({});
    const double x=edge(.32),y=edge(.16);
    color(311,150,x);color(312,150,1-x);
    color(350,119,y);color(350,120,1-y);
    color(311,119,x*y);color(312,120,(1-x)*(1-y));
    color(350,329,1);color(350,330,0);
    render({true,0,.16f});
    color(311,150,0);color(350,119,y);
    render({true,.32f,0});
    color(311,150,x);color(350,119,0);
    render({false});
    color(311,150,0);color(312,150,1);
    const auto original=image;
    render({true,0,0});
    require(image==original,"Zero spread changed unfiltered output");
}
std::string hex(const std::array<std::uint8_t,32>& bytes) {
    std::string result;
    for(auto b:bytes) { result += "0123456789abcdef"[b>>4]; result += "0123456789abcdef"[b&15]; }
    return result;
}
}
int main() {
    auto file=std::filesystem::temp_directory_path()/"starrider-sha256-check.bin";
    struct Cleanup { std::filesystem::path file; ~Cleanup(){std::error_code e;std::filesystem::remove(file,e);} } cleanup{file};
    try {
        {std::ofstream out(file,std::ios::binary);}
        require(hex(sr::sha256_file(file))=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","Empty SHA-256");
        {std::ofstream out(file,std::ios::binary);out<<"prefixabc";}
        require(hex(sr::sha256_file(file,6))=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad","Offset SHA-256");
        {std::ofstream out(file,std::ios::binary);for(unsigned i=0;i<1000000;++i)out.put('a');}
        require(hex(sr::sha256_file(file))=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0","Multiblock SHA-256");
        require(hex(sr::sha256_bytes({}))=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855","Empty memory SHA-256");
        const std::vector<unsigned char> million(1000000,'a');
        require(sr::sha256_bytes(million)==sr::sha256_file(file),"Memory/stream multiblock SHA-256 differs");
        for(unsigned length:{1u,55u,56u,63u,64u,65u,65535u,65536u,65537u}) {
            std::vector<unsigned char> data(length);
            for(unsigned n=0;n<length;++n)data[n]=static_cast<unsigned char>(n*37);
            {std::ofstream out(file,std::ios::binary|std::ios::trunc);out.write(reinterpret_cast<const char*>(data.data()),data.size());}
            require(sr::sha256_bytes(data)==sr::sha256_file(file),"Memory/stream SHA-256 padding or buffer boundary differs");
        }
        std::vector<std::uint32_t> full(640*480,0xff123456u);
        require(sr::bezel_to_output(full,480)==full,"Native bezel changed at load time");
        std::vector<std::uint32_t> legacy_bezel(640*520);
        for(unsigned y=0;y<520;++y)for(unsigned x=0;x<640;++x)
            legacy_bezel[y*640+x]=(y%3)?0xffff00ffu:0xff000000u|y;
        const auto converted=sr::bezel_to_output(legacy_bezel,520);
        require(converted.size()==640*480,"Converted bezel dimensions");
        for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
            require(converted[y*640+x]==legacy_bezel[((2*y+1)*520/960)*640+x],
                    "Bezel conversion changed coordinates or blended the transparency key");

        constexpr unsigned source_width=sr::media::RfBundle::width;
        constexpr unsigned source_height=sr::media::RfBundle::height;
        auto disc=std::make_shared<std::vector<std::uint32_t>>(source_width*source_height);
        for(unsigned y=0;y<source_height;++y)for(unsigned x=0;x<source_width;++x)
            (*disc)[y*source_width+x]=0xff000000u | ((x&255u)<<8) | (y&255u);
        sr::DisplayLayers indexed;
        indexed.hide_bezel=true;
        indexed.foreground.enabled=false; // Check the unfiltered cell boundaries first.
        indexed.disc_source=disc;
        indexed.rf_pair=sr::RfDisplayPair{{sr::RfDisplayField{170,true,true},
                                          sr::RfDisplayField{170,true,false}}};
        sr::DisplayCompositor compositor;
        std::vector<std::uint32_t> composite;
        compositor.compose(indexed,624,480,composite);
        require(composite[20]==disc->at(42*source_width+357),"Indexed field A road registration");
        require(composite[624+20]==0xff000000u,"Indexed field B video gate");
        require(composite[330*624]==disc->at(374*source_width+17),"Indexed left score registration");
        std::array<std::uint8_t,sr::detail::vgg_pixel_bytes> sprite{};
        std::array<std::uint32_t,16> palette{};
        palette[1]=0xffff00ffu;
        // Mark the first cell and the two cells straddling the main center.
        sprite[180]=0x10;
        sprite[75*256+180]=0x01;
        sprite[76*256+180]=0x10;
        // A two-cell rider in the mirror and a separate score glyph.
        sprite[80*256+186]=0x11;
        sprite[40*256+186]=0x10;
        sr::detail::OverlayScanout scan;
        scan.advance(180,sprite.data(),palette.data(),false);
        scan.advance(186,sprite.data(),palette.data(),false);
        indexed.overlay=scan.snapshot();
        indexed.rf_pair->field[1]={170,false,true};
        compositor.compose(indexed,624,480,composite);
        for(unsigned y:{328u,329u}) {
            const auto row=composite.begin()+y*624;
            require(row[7]!=palette[1] && row[8]==palette[1],"Main left edge extended or clipped");
            require(row[309]!=palette[1] && row[310]==palette[1] &&
                    row[313]==palette[1] && row[314]!=palette[1],"Main foreground off center");
        }
        require(composite[328*624+20]==disc->at(370*source_width+357),"Expanded road moved relative to foreground");
        require(composite[329*624+20]==disc->at(373*source_width+17),"Bypass moved relative to foreground");
        require(composite[329*624]==0xff000000u,"Out-of-range bypass wrapped at left edge");
        require(composite[330*624+20]==disc->at(374*source_width+40),"Main crop leaked into panel");
        for(unsigned y:{340u,341u}) {
            const auto row=composite.begin()+y*624;
            require(row[148]==palette[1],"Score glyph moved with mirror");
            require(row[308]==palette[1] && row[311]==palette[1] && row[320]!=palette[1],"Mirror sprite registration");
            require(row[426]==disc->at((y+44)*source_width+483),"Right edge of mirror cutout");
            require(row[450]==disc->at((y+44)*source_width+524),"Right score registration");
        }
        // Alternating black and white columns distinguish interpolation from
        // point sampling. The mirror center falls between source columns 354
        // and 355. At twice the width, adjacent pixels share one raster column.
        for(unsigned y:{404u,405u})for(unsigned x=0;x<source_width;++x)
            (*disc)[y*source_width+x]=(x&1)?0xffffffffu:0xff000000u;
        compositor.compose(indexed,640,480,composite);
        for(unsigned y:{360u,361u})
            require((composite[y*640+320]&255u)==188 && (composite[y*640+321]&255u)==43,
                    "Rearview background lost horizontal interpolation");
        compositor.compose(indexed,1280,960,composite);
        for(unsigned y:{720u,722u})
            require((composite[y*1280+640]&255u)==118 && (composite[y*1280+641]&255u)==252,
                    "Rearview sampling snapped to raster columns when enlarged");
        check_foreground_filter();
        std::cout<<"Shared host image contracts and SHA-256 vectors passed\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
