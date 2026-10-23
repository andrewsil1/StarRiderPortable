#include "core.hpp"
#include <future>
#include <iostream>
#include <stdexcept>

void require(bool value,const char* why){if(!value)throw std::runtime_error(why);}
int main(int argc,char** argv){try {
    require(argc==2,"Assets required");sr::load(argv[1]);
    std::array<std::uint8_t,40960> bytes{};
    std::array<std::uint32_t,1024> colors{};
    std::vector<std::uint32_t> legacy_video(640*520),video(640*480),expected,actual,live;
    for(unsigned n=0;n<legacy_video.size();++n)legacy_video[n]=0xff000000u|((n*2654435761u)&0xffffffu);
    for(unsigned y=0;y<480;++y)
        std::copy_n(legacy_video.data()+((2*y+1)*520/(2*480))*640,640,video.data()+y*640);
    unsigned cases=0;
    for(unsigned palette:{0u,1u,9u,63u})for(bool opaque:{false,true}) {
        for(unsigned n=0;n<bytes.size();++n) {bytes[n]=std::uint8_t((n*73+n/256)&255);sr::write_memory(n,bytes[n]);}
        for(unsigned n=0;n<160;++n) {
            const unsigned lo=(n*37)&255,hi=0xf0|((n*7)&15);
            sr::write_memory(0xc000+n*2,lo);sr::write_memory(0xc001+n*2,hi);
            colors[n]=0xff000000u|((((lo&15)*15>>4)*16)<<16)|((((lo>>4)*15>>4)*16)<<8)|(((hi&15)*15>>4)*16);
        }
        sr::write_memory(0xcbe0,palette);sr::write_memory(0xcbd0,opaque?1:0);
        auto legacy=legacy_video;
        // Retain the pre-extraction compositor as an independent geometry oracle.
        for(int f=0;f<40960;++f) {
            const int x=(f/256)*2,y=f%256,c[2]={bytes[f]>>4,bytes[f]&15};
            for(int n=0;n<2;++n)if(c[n] || opaque) {
                const auto color=colors[c[n]+palette*16];
                for(int dy=0;dy<=2;++dy)for(int dx=0;dx<=2;++dx)
                    if((x+n)*2+dx<640 && y*2+dy<520)legacy[(y*2+dy)*640+(x+n)*2+dx]=color;
            }
        }
        expected.resize(640*480);
        for(unsigned y=0;y<480;++y)
            std::copy_n(legacy.data()+((2*y+1)*520/(2*480))*640,640,expected.data()+y*640);
        sr::composite(live,video);require(live==expected,"Direct output differs from calibrated legacy image");
        const auto snapshot=sr::capture_overlay();
        auto rendered=std::async(std::launch::async,[snapshot,video]{std::vector<std::uint32_t> out;snapshot.composite(out,video);return out;});
        // Concurrent live writes must not affect the transferred field copy.
        for(unsigned n=0;n<bytes.size();++n)sr::write_memory(n,255-bytes[n]);
        sr::write_memory(0xc000,0);sr::write_memory(0xc001,0);sr::write_memory(0xcbe0,3);sr::write_memory(0xcbd0,opaque?0:1);
        require(rendered.get()==expected,"Captured field changed with live VRAM/palette/control writes");
        snapshot.composite(actual,video);require(actual==expected,"Captured field did not remain reusable");
        ++cases;
    }
    // The bottom native row must be mapped, not discarded to manufacture 240 rows.
    bytes.fill(0);bytes.back()=0x10;colors.fill(0);colors[1]=0xffabcdefu;
    sr::detail::composite_overlay(actual,std::vector<std::uint32_t>(640*480,0xff000000u),bytes.data(),colors.data(),false);
    require(actual[473*640+636]==0xffabcdefu && actual[474*640+636]==0xff000000u,
            "Native VGG row 255 was cropped or its bottom margin changed");
    // An erase behind the beam must not remove this scan's pixels. Palette and
    // zero-color opacity also belong to their scan row, not the capture time.
    sr::detail::OverlayScanout scanout;
    bytes.fill(0);colors.fill(0xff000000u);
    colors[0]=0xffcc7700u;colors[1]=0xffff0000u;bytes[60]=0x10;
    scanout.advance(60,bytes.data(),colors.data(),false);
    bytes[60]=0;colors[1]=0xff0000ffu;
    scanout.advance(60,bytes.data(),colors.data(),true); // same row: no resample
    bytes[61]=0x10;scanout.advance(61,bytes.data(),colors.data(),false);
    bytes[61]=0;scanout.advance(62,bytes.data(),colors.data(),true);
    scanout.advance(63,bytes.data(),colors.data(),false);
    const auto scanned=scanout.snapshot();
    const std::vector<std::uint32_t> backdrop(640*480,0xff123456u);
    scanned.composite(actual,backdrop);
    require(actual[sr::output_row(120)*640]==0xffff0000u,"Erase or palette write changed a scanned row");
    require(actual[sr::output_row(122)*640]==0xff0000ffu,"Per-row palette was not captured");
    require(actual[sr::output_row(124)*640]==0xffcc7700u,"Opaque zero-color row was not captured");
    require(actual[sr::output_row(128)*640]==0xff123456u,"Transparent rows overwrote the background");
    scanout.advance(256,bytes.data(),colors.data(),true); // outside VRAM rows
    colors[1]=0xff00ff00u;bytes[60]=0x10;
    scanout.advance(60,bytes.data(),colors.data(),false);
    scanout.snapshot().composite(actual,backdrop);
    require(actual[sr::output_row(120)*640]==0xff00ff00u,"Next scan did not replace the old row");
    scanned.composite(actual,backdrop);
    require(actual[sr::output_row(120)*640]==0xffff0000u,"Next scan changed an immutable snapshot");
    scanout.reset();require(!scanout.has_rows(),"Reset retained scanout readiness");
    scanout.snapshot().composite(actual,backdrop);
    require(actual==backdrop,"Reset retained pixels from the previous game");
    std::cout<<"PASS "<<cases<<" complete pixel comparisons, palette bounds, transparency, concurrent snapshot isolation and raster capture\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
