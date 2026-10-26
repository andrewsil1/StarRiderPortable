#include "sdl_host.hpp"
#include "video_background.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>

// Independent CPU reference for the direct GL/GLES sampling path. It deliberately
// uses decoded integer texels rather than any production compositor helpers.
std::uint32_t reference(const sr::DisplayLayers& l,sr::DisplayViewport a,unsigned x,unsigned y,bool linear,bool none) {
    if(x<a.x || y<a.y || x>=a.x+a.width || y>=a.y+a.height)return 0xff000000u;
    x-=a.x;y-=a.y;
    const auto old=l.background[((2*y+1)*480/(2*a.height))*640+(2*x+1)*640/(2*a.width)];
    if(none || (!l.disc_full_gpu && x<a.width/2))return old;
    const float lx=(float(x)+.5f)*640/a.width,ly=(float(y)+.5f)*480/a.height;
    float px=0,py=0;int minx=0,miny=0,maxx=759,maxy=335;
    if(ly>=23 && ly<333) {
        const float q=(lx-l.disc_displacement)/(l.disc_expanded?2.f:1.f);
        if(q<0 || q>=760)return old;
        px=q-.5f;py=ly*520/480-25-.5f;
    } else if(lx>=199 && lx<432 && ly>=334 && ly<444) {
        px=219+(lx-199)*301/233-.5f;py=336+ly*520/480-362-.5f;
        minx=219;miny=336;maxx=519;maxy=454;
    } else return old;
    const int bx=int(std::floor(px)),by=int(std::floor(py));
    auto weight=[](float t){t=std::abs(t);constexpr float c=-.75f;return t<=1?(c+2)*t*t*t-(c+3)*t*t+1:(t<2?c*t*t*t-5*c*t*t+8*c*t-4*c:0.f);};
    std::uint32_t result=0xff000000u;
    for(unsigned shift:{0u,8u,16u}) {
        auto texel=[&](int tx,int ty){return float(((*l.disc_source)[std::clamp(ty,miny,maxy)*760+std::clamp(tx,minx,maxx)]>>shift)&255);};
        float sum=0;for(int dy=-1;dy<=2;++dy)for(int dx=-1;dx<=2;++dx)
            sum+=texel(bx+dx,by+dy)*weight(float(bx+dx)-px)*weight(float(by+dy)-py);
        const auto a=texel(bx,by),b=texel(bx+1,by),c=texel(bx,by+1),d=texel(bx+1,by+1);
        if(linear) {
            const float fx=px-bx,fy=py-by;
            sum=(a*(1-fx)+b*fx)*(1-fy)+(c*(1-fx)+d*fx)*fy;
        }
        result|=std::uint32_t(std::lround(std::clamp(sum,std::min({a,b,c,d}),std::max({a,b,c,d}))))<<shift;
    }
    return result;
}
int main(int argc,char** argv) {try {
    std::vector<std::string> args={"--no-config","--test-inputs","--no-audio","--vsync","off","--size","853x641"};
    args.insert(args.end(),argv+1,argv+argc);
    auto options=sr::linux_host::parse_options(args);
    sr::linux_host::Session session(options);
    auto picture=std::make_shared<std::vector<std::uint32_t>>(760*488);
    for(unsigned y=0;y<488;++y)for(unsigned x=0;x<760;++x)
        (*picture)[y*760+x]=0xff000000u|(((x/7*31+y/11*17)&255)<<16)|(((x*3+y*5)&255)<<8)|(((x/2+y/3)%2)*255);
    for(auto filter:{sr::VideoFilter::cubic,sr::VideoFilter::bilinear,sr::VideoFilter::none}) {
    options.video_filter=filter;sr::linux_host::Video video(options);
    const bool linear=filter==sr::VideoFilter::bilinear;
    const bool none=filter==sr::VideoFilter::none;
    // The Pi's hardware bilinear interpolation plus framebuffer conversion
    // differs by up to 3/255 on this high-contrast stress pattern, as in the
    // existing coverage shader check. Manual cubic keeps the stricter gate.
    const unsigned tolerance=none?0u:linear?3u:2u;
    for(auto size:{std::pair{853u,641u},std::pair{1920u,1080u},std::pair{3840u,2160u}})
    for(bool full:{false,true})for(bool expanded:{false,true}) {
        const auto [w,h]=size;const auto area=sr::display_viewport(w,h);
        sr::DisplayLayers layers;layers.hide_bezel=true;layers.disc_source=picture;
        layers.disc_full_gpu=full;layers.disc_expanded=expanded;layers.disc_displacement=expanded?-433:-50;
        sr::video_background(*picture,{0,0,layers.disc_displacement,expanded,true},layers.background);
        const auto actual=video.readback_layers_at(layers,w,h);
        unsigned maximum=0,checked=0,changed=0,left_changed=0;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x) {
            const bool inside=x>=area.x && y>=area.y && x<area.x+area.width && y<area.y+area.height;
            const bool gpu=!none && inside && (full || x-area.x>=area.width/2);
            if(gpu && (x%7 || y%7))continue;
            const auto expected=reference(layers,area,x,y,linear,none),pixel=actual[y*w+x];
            for(unsigned shift:{0u,8u,16u})maximum=std::max(maximum,unsigned(std::abs(int((expected>>shift)&255)-int((pixel>>shift)&255))));
            if(gpu) {
                ++checked;const auto sx=(2*(x-area.x)+1)*640/(2*area.width),sy=(2*(y-area.y)+1)*480/(2*area.height);
                if(pixel!=layers.background[sy*640+sx]) {++changed;if(x-area.x<area.width/2)++left_changed;}
            }
        }
        if(maximum>tolerance || (!none && (!checked || !changed || (full && !left_changed))))throw std::runtime_error("GL/GLES filter/reference mismatch max="+std::to_string(maximum));
        std::cout<<(none?"none":linear?"bilinear":"cubic")<<' '<<(full?"full":"split")<<' '<<w<<'x'<<h<<" stretch="<<(expanded?2:1)<<" samples="<<checked<<" max_error="<<maximum<<std::endl;
        if(full && expanded) {
            // Reuse the same source while panning, then replace it with changed
            // pixels at the same size. A stale vertical cache fails the latter.
            for(bool changed_source:{false,true}) {
                layers.disc_displacement+=13;
                if(changed_source) {
                    auto changed=std::make_shared<std::vector<std::uint32_t>>(*picture);
                    for(auto& pixel:*changed)pixel^=0x00ffffffu;
                    layers.disc_source=changed;
                }
                const auto again=video.readback_layers_at(layers,w,h);
                unsigned error=0;
                for(unsigned y=0;y<h;y+=7)for(unsigned x=0;x<w;x+=7) {
                    const auto expected=reference(layers,area,x,y,linear,none),pixel=again[y*w+x];
                    for(unsigned shift:{0u,8u,16u})error=std::max(error,unsigned(std::abs(int((expected>>shift)&255)-int((pixel>>shift)&255))));
                }
                if(error>tolerance)throw std::runtime_error("GL/GLES pan/source-change mismatch max="+std::to_string(error));
            }
        }
    }
    }
    std::cout<<"PASS GL/GLES cubic, bilinear and exact legacy none; source changes, expansion, split/full and resize\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
