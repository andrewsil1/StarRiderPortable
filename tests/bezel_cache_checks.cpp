#include "display_layers.hpp"
#include <chrono>
#include <iostream>
#include <cmath>

void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
int main() {try {
    auto artwork=std::make_shared<std::vector<std::uint32_t>>(1440*1080);
    for(unsigned y=0;y<1080;++y)for(unsigned x=0;x<1440;++x)
        (*artwork)[y*1440+x]=(x>20 && x<1410 && y>18 && y<1000)?0x12ff00ffu:
            0xff000000u|((x*83+y*137)&0x00fffffeu);
    sr::DisplayLayers layers{std::vector<std::uint32_t>(640*480,0xff123456u),{},artwork,false,1440,1080};
    sr::BezelCache cache;sr::DisplayCompositor display;std::vector<std::uint32_t> output;
    unsigned revision=0;
    for(const auto [w,h]:{std::pair{1440u,1080u},std::pair{1024u,768u},std::pair{853u,639u},std::pair{160u,120u},std::pair{1440u,1080u}}) {
        require(cache.prepare(artwork,1440,1080,w,h),"HD artwork rejected");
        require(cache.revision()==++revision,"Resize must rebuild exactly once");
        display.compose(layers,w,h,output);
        // Independent continuous-coordinate area oracle, including keyed pixels
        // with non-FF alpha. Compare final composition, not only cache contents.
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
            const double l=double(x)*1440/w,r=double(x+1)*1440/w;
            const double t=double(y)*1080/h,b=double(y+1)*1080/h;
            double sum[4]={};
            for(unsigned sy=unsigned(t);sy<std::ceil(b);++sy)for(unsigned sx=unsigned(l);sx<std::ceil(r);++sx) {
                const auto c=(*artwork)[sy*1440+sx];
                if((c&0xffffffu)==0xff00ffu)continue;
                const double weight=(std::min(r,double(sx+1))-std::max(l,double(sx)))*(std::min(b,double(sy+1))-std::max(t,double(sy)))/((r-l)*(b-t));
                for(unsigned k=0;k<3;++k)sum[k]+=((c>>(k*8))&255)*weight;
                sum[3]+=255*weight;
            }
            const unsigned alpha=unsigned(sum[3]+0.500001);
            auto actual=output[std::size_t(y)*w+x];
            for(unsigned k=0;k<3;++k) {
                const unsigned expected=std::min(255u,unsigned(sum[k]+0.500001)+(((0xff123456u>>(k*8))&255)*(255-alpha)+127)/255);
                require(std::abs(int((actual>>(k*8))&255)-int(expected))<=1,"HD area pixel or opening differs");
            }
        }
        for(unsigned i=0;i<120;++i) {
            cache.prepare(artwork,1440,1080,w,h);
            display.compose(layers,w,h,output);
        }
        require(cache.revision()==revision && display.bezel_revision()==revision,"Fixed-size frames rescaled bezel");
        layers.hide_bezel=true;display.compose(layers,w,h,output);
        require(output==layers.background || output==std::vector<std::uint32_t>(std::size_t(w)*h,0xff123456u),"Hide did not bypass bezel");
        layers.hide_bezel=false;display.compose(layers,w,h,output);
        require(display.bezel_revision()==revision,"Visibility toggle rebuilt bezel");
    }
    auto replacement=std::make_shared<const std::vector<std::uint32_t>>(*artwork);
    cache.prepare(replacement,1440,1080,1440,1080);
    require(cache.revision()==++revision,"Artwork replacement must invalidate cache");
    require(!cache.prepare({},1440,1080,1440,1080),"Missing artwork accepted");
    require(!cache.prepare(artwork,640,480,1440,1080),"Mismatched dimensions accepted");
    require(cache.revision()==revision,"Invalid artwork altered cache");
    require(sr::valid_bezel_size(1440,1080) && !sr::valid_bezel_size(1440,1081) && !sr::valid_bezel_size(8192,6144),"Bezel size validation");
    auto legacy=sr::bezel_artwork(std::vector<std::uint32_t>(640*520,0xffff00ffu),640,520);
    require(legacy.width==640 && legacy.height==480 && legacy.pixels->size()==640*480,"Legacy normalization changed");
    const auto began=std::chrono::steady_clock::now();
    for(unsigned i=0;i<100000;++i)cache.prepare(replacement,1440,1080,1440,1080);
    require(cache.revision()==revision,"Warm-cache timing rescaled bezel");
    std::cout<<"PASS HD pixels, exact keyed openings, resize, replacement, visibility and legacy; 100000 unchanged frames, rebuilds=0; cache-check ns="
        <<std::chrono::duration<double,std::nano>(std::chrono::steady_clock::now()-began).count()/100000<<'\n';
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
