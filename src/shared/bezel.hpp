#pragma once
#include "display_geometry.hpp"
#include <filesystem>
#include <memory>

namespace sr {
// Artwork stays immutable while queued fields and presentation owners share it.
struct BezelArtwork {
    std::shared_ptr<const std::vector<std::uint32_t>> pixels;
    unsigned width=640,height=480;
};
inline bool valid_bezel_size(unsigned width,unsigned height) {
    return width && height && width<=4096 && height<=4096 &&
        (std::uint64_t(width)*3==std::uint64_t(height)*4 || (width==640 && height==520));
}
inline BezelArtwork bezel_artwork(std::vector<std::uint32_t> pixels,unsigned width,unsigned height) {
    if(!valid_bezel_size(width,height) || pixels.size()!=std::size_t(width)*height)
        throw std::runtime_error("Cabinet bezel must be 4:3, at most 4096 per side, or legacy 640x520");
    if(width==640 && height==520) {pixels=bezel_to_output(std::move(pixels),height);height=480;}
    return {std::make_shared<const std::vector<std::uint32_t>>(std::move(pixels)),width,height};
}
inline std::filesystem::path preferred_bezel_path(const std::filesystem::path& directory) {
    const auto hd=directory/"frontal-hd.bmp";
    return std::filesystem::exists(hd)?hd:directory/"frontal.bmp";
}

// Retain point-keyed pixels for the older 640x480 diagnostic compositor.
inline std::vector<std::uint32_t> diagnostic_bezel(const BezelArtwork& art) {
    std::vector<std::uint32_t> result(640*480);
    for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
        result[y*640+x]=(*art.pixels)[std::size_t((2*y+1)*art.height/960)*art.width+(2*x+1)*art.width/1280];
    return result;
}

class BezelCache {
    std::shared_ptr<const std::vector<std::uint32_t>> source;
    unsigned source_width=0,source_height=0,width_=0,height_=0;
    std::uint64_t revision_=0;
    std::vector<std::uint32_t> pixels_;
    struct Run {std::size_t offset,count;};
    std::vector<Run> opaque;
public:
    // A presentation owner holds its own cache; producers never resize it.
    // Hiding artwork does not invalidate it. Moving a same-size viewport only
    // changes its placement, not the resampled pixels or GPU texture.
    bool prepare(const std::shared_ptr<const std::vector<std::uint32_t>>& image,
                 unsigned source_w,unsigned source_h,unsigned width,unsigned height) {
        if(!image || !source_w || !source_h || !width || !height ||
           image->size()!=std::size_t(source_w)*source_h)return false;
        if(source==image && source_width==source_w && source_height==source_h && width_==width && height_==height)return true;
        std::vector<std::uint32_t> pixels(std::size_t(width)*height);
        std::vector<Run> runs;
        std::size_t start=0;bool in_run=false;
        // Integrate source texel area once per viewport. Keyed pixels contribute
        // zero coverage and zero RGB, preventing magenta fringes. Cached colors
        // are premultiplied by coverage for the CPU and both GPU adapters.
        const double area=double(source_w)*source_h;
        for(unsigned y=0;y<height;++y) {
            const std::uint64_t top=std::uint64_t(y)*source_h,bottom=std::uint64_t(y+1)*source_h;
            for(unsigned x=0;x<width;++x) {
                const std::uint64_t left=std::uint64_t(x)*source_w,right=std::uint64_t(x+1)*source_w;
                double sum[4]={};
                for(unsigned sy=unsigned(top/height);sy<(bottom+height-1)/height;++sy)
                    for(unsigned sx=unsigned(left/width);sx<(right+width-1)/width;++sx) {
                        const auto c=(*image)[std::size_t(sy)*source_w+sx];
                        if((c&0xffffffu)==0xff00ffu)continue;
                        const auto wy=std::min(bottom,std::uint64_t(sy+1)*height)-std::max(top,std::uint64_t(sy)*height);
                        const auto wx=std::min(right,std::uint64_t(sx+1)*width)-std::max(left,std::uint64_t(sx)*width);
                        const double weight=double(wx)*wy;
                        for(unsigned channel=0;channel<3;++channel)sum[channel]+=((c>>(channel*8))&255)*weight;
                        sum[3]+=255*weight;
                    }
                std::uint32_t color=0;
                for(unsigned channel=0;channel<4;++channel)color|=std::uint32_t(sum[channel]/area+0.5)<<(channel*8);
                const auto i=std::size_t(y)*width+x;pixels[i]=color;
                const bool solid=(color>>24)!=0;
                if(solid && !in_run){start=i;in_run=true;}
                if(!solid && in_run){runs.push_back({start,i-start});in_run=false;}
            }
        }
        if(in_run)runs.push_back({start,pixels.size()-start});
        pixels_=std::move(pixels);opaque=std::move(runs);
        source=image;source_width=source_w;source_height=source_h;width_=width;height_=height;++revision_;
        return true;
    }
    void composite(std::vector<std::uint32_t>& output) const {
        if(output.size()!=pixels_.size())throw std::runtime_error("Cached bezel destination size changed");
        for(const auto run:opaque)for(auto i=run.offset;i<run.offset+run.count;++i) {
            const auto frame=pixels_[i],alpha=frame>>24;
            if(alpha==255){output[i]=frame;continue;}
            std::uint32_t result=0xff000000u;
            for(unsigned shift:{0u,8u,16u})result|=std::min(255u,((frame>>shift)&255)+(((output[i]>>shift)&255)*(255-alpha)+127)/255)<<shift;
            output[i]=result;
        }
    }
    const std::vector<std::uint32_t>& pixels() const {return pixels_;}
    unsigned width() const {return width_;}
    unsigned height() const {return height_;}
    std::uint64_t revision() const {return revision_;}
};
}
