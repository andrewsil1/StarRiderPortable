#include "video_background.hpp"
#include "display_geometry.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

// Independent prior-canvas oracle, downsampled only in this test. Production
// must produce the calibrated image directly, without allocating that canvas.
void reference(const std::vector<std::uint32_t> &v,const sr::VideoRequest &r,std::vector<std::uint32_t> &out) {
    out.assign(640*520,0xff000000u);
    for(int bottom=0;bottom<488;++bottom) {
        int y=513-bottom-(bottom>=152?1:0);
        int origin=r.displacement-5;
        int stretch=r.expanded && bottom>=152?2:1;
        if(r.expanded && bottom<152) origin=-50;
        if(bottom>=152) origin+=5;
        for(int x=0;x<760;++x) for(int n=0;n<stretch;++n) {
            int dx=origin+x*stretch+n;
            if(dx>=0 && dx<640 && y>=0 && y<520) out[y*640+dx]=v[(487-bottom)*760+x];
        }
    }
    std::fill(out.begin()+361*640,out.end(),0xff000000u);
    for(int y=362;y<481;++y)for(int x=199;x<432;++x)
        out[y*640+x]=v[(y-26)*760+219+(2*(x-199)+1)*301/466];
}
int main(int argc,char**) {try {
    std::vector<std::uint32_t> v(760*488),a,b;
    for(unsigned n=0;n<v.size();++n) v[n]=0xff000000u|((n*2654435761u)&0xffffffu);
    for(int displacement:{-1521,-1520,-1519,-1073,-761,-760,-759,-641,-640,-639,-381,-380,-379,
        -51,-50,-49,-6,-5,-4,-3,-2,-1,0,1,2,3,4,5,6,50,127,255,639,640,641,65535,130000})
    for(bool expanded:{false,true}) {
        sr::VideoRequest r{};r.displacement=displacement;r.expanded=expanded;
        reference(v,r,a);sr::video_background(v,r,b);
        if(b.size()!=640*480)throw std::runtime_error("Wrong native output size");
        for(unsigned y=0;y<480;++y)
            if(!std::equal(a.begin()+((2*y+1)*520/960)*640,a.begin()+((2*y+1)*520/960+1)*640,b.begin()+y*640))
                throw std::runtime_error("Direct composition differs from calibrated image at displacement "+std::to_string(displacement));
        // The lower viewport is fixed, regardless of steering/expansion mode.
        sr::VideoRequest centered{};centered.displacement=-380;centered.expanded=true;
        std::vector<std::uint32_t> stable;sr::video_background(v,centered,stable);
        if(!std::equal(b.begin()+333*640,b.end(),stable.begin()+333*640))
            throw std::runtime_error("Rear view moves with the road window");
        for(int y=334;y<444;++y) {
            for(int x:{0,16,175,198,432,453,623,639})
                if(b[y*640+x]!=0xff000000u)throw std::runtime_error("Disc video leaks into VGG side panels");
        }
    }
    sr::VideoRequest r{};sr::video_background(v,r,b);
    // Independent landmark checks: source center, aperture corners and row split.
    if(b[334*640+199]!=v[336*760+219] || b[443*640+431]!=v[454*760+519] ||
       b[389*640+316]!=v[395*760+370] || b[444*640+316]!=0xff000000u ||
       b[333*640+316]!=0xff000000u)
        throw std::runtime_error("Rear-view source landmarks or clipping changed");
    for(auto size:{std::pair{640u,480u},std::pair{1920u,1080u},std::pair{640u,520u}}) {
        const auto area=sr::display_viewport(size.first,size.second);
        if(area.width*3!=area.height*4 || area.x*2+area.width!=size.first || area.y*2+area.height!=size.second)
            throw std::runtime_error("Display is not centered 4:3");
    }
    std::cout<<"PASS 74 complete native-output comparisons; rear-view landmarks, split, side panels; 4:3 letterboxing\n";
    if(argc>1) {
        std::uint64_t checksum=0;
        for(bool optimized:{false,true}) {
            const auto begin=std::chrono::steady_clock::now();
            for(int n=0;n<2000;++n) {
                sr::VideoRequest r{};r.displacement=-380+n%127;r.expanded=n&1;
                if(optimized) sr::video_background(v,r,b);else reference(v,r,b);
                checksum+=b[(n*137)%b.size()];
            }
            std::cout<<(optimized?"candidate":"baseline")<<"_transform_ms="
                <<std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count()/2000<<'\n';
        }
        std::cout<<"checksum="<<checksum<<'\n';
    }
    return 0;
}catch(const std::exception &e){std::cerr<<e.what()<<'\n';return 1;}}
