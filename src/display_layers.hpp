#pragma once
#include "overlay_snapshot.hpp"
#include <memory>

namespace sr {
// Immutable presentation payload: device owners compose after their final
// viewport size is known, including resize after producer submission.
struct DisplayLayers {
    std::vector<std::uint32_t> background;
    OverlaySnapshot overlay;
    std::shared_ptr<const std::vector<std::uint32_t>> bezel;
    bool hide_bezel=false;
};
class DisplayCompositor {
    detail::CoverageOverlay coverage;
public:
    void compose(const DisplayLayers& layers,unsigned width,unsigned height,
                 std::vector<std::uint32_t>& out) {
        if(layers.background.size()!=output_pixels || !width || !height)
            throw std::runtime_error("Invalid layered display dimensions");
        out.resize(std::size_t(width)*height);
        for(unsigned y=0;y<height;++y) {
            const auto sy=std::uint64_t(2*y+1)*output_height/(2*height);
            for(unsigned x=0;x<width;++x) {
                const auto sx=std::uint64_t(2*x+1)*output_width/(2*width);
                out[std::size_t(y)*width+x]=layers.background[sy*output_width+sx];
            }
        }
        layers.overlay.composite_coverage(out,width,height,coverage);
        if(layers.hide_bezel || !layers.bezel || layers.bezel->size()!=output_pixels)return;
        // Key the original artwork, then sample it. Never filter magenta into
        // the opening, nor blur generated text together with bezel artwork.
        for(unsigned y=0;y<height;++y) {
            const auto sy=std::uint64_t(2*y+1)*output_height/(2*height);
            for(unsigned x=0;x<width;++x) {
                const auto sx=std::uint64_t(2*x+1)*output_width/(2*width);
                const auto color=(*layers.bezel)[sy*output_width+sx];
                if((color&0xffffffu)!=0xff00ffu)out[std::size_t(y)*width+x]=color;
            }
        }
    }
};
}
