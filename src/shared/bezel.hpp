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
        for(unsigned y=0;y<height;++y) {
            const auto sy=std::uint64_t(2*y+1)*source_h/(2*height);
            for(unsigned x=0;x<width;++x) {
                const auto sx=std::uint64_t(2*x+1)*source_w/(2*width);
                const auto i=std::size_t(y)*width+x;
                const auto color=(*image)[sy*source_w+sx];pixels[i]=color;
                const bool solid=(color&0xffffffu)!=0xff00ffu;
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
        for(const auto run:opaque)std::copy_n(pixels_.data()+run.offset,run.count,output.data()+run.offset);
    }
    const std::vector<std::uint32_t>& pixels() const {return pixels_;}
    unsigned width() const {return width_;}
    unsigned height() const {return height_;}
    std::uint64_t revision() const {return revision_;}
};
}
