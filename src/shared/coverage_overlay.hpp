#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace sr::detail {
// Exact box coverage of native cells, in integer units of destination pixels.
// Weights for every output pixel sum to the source extent, including margin.
// Precompute the footprint of each destination pixel. Reuse it until the
// viewport changes so the CPU reference doesn't repeat the geometry per field.
class CoverageAxis {
public:
    struct Cell {unsigned index,weight;};
    std::vector<std::vector<Cell>> cells;
    void reset(unsigned source,unsigned destination) {
        cells.assign(destination,{});
        for(unsigned d=0;d<destination;++d) {
            const std::uint64_t lo=std::uint64_t(d)*source,hi=lo+source;
            for(unsigned s=unsigned(lo/destination);std::uint64_t(s)*destination<hi;++s) {
                const auto overlap=std::min(hi,std::uint64_t(s+1)*destination)-
                    std::max(lo,std::uint64_t(s)*destination);
                cells[d].push_back({s,unsigned(overlap)});
            }
        }
    }
};

class CoverageOverlay {
    CoverageAxis horizontal,vertical;
    unsigned width_=0,height_=0;
    struct Pixel {unsigned red=0,green=0,blue=0,alpha=0;};
    std::vector<Pixel> horizontal_rows;
    std::vector<bool> visible_rows;
public:
    template<class Byte,class Row>
    void composite(std::vector<std::uint32_t>& image,unsigned width,unsigned height,
                   const Byte* bytes,const Row* rows) {
        if(!width || !height || image.size()!=std::size_t(width)*height)
            throw std::runtime_error("Invalid overlay coverage dimensions");
        if(width!=width_ || height!=height_) {
            horizontal.reset(320,width);vertical.reset(260,height);
            width_=width;height_=height;
            horizontal_rows.resize(std::size_t(width)*260);
            visible_rows.resize(260);
        }
        // Filter horizontally once per native row, rather than decoding the
        // same packed VRAM and palette again for each enlarged display row.
        // Keep unrounded premultiplied sums for the vertical pass.
        for(unsigned y=0;y<260;++y) {
            bool visible=y<256 && rows[y].opaque;
            if(y<256 && !visible)for(unsigned x=0;x<160;++x)visible=visible || bytes[x*256+y]!=0;
            visible_rows[y]=visible;
            if(!visible)continue;
            const auto& row=rows[y];
            auto* destination=horizontal_rows.data()+std::size_t(y)*width;
            for(unsigned x=0;x<width;++x) {
                Pixel p;
                for(auto sx:horizontal.cells[x]) {
                    const auto packed=unsigned(bytes[(sx.index/2)*256+y]);
                    const auto index=(sx.index&1)?packed&15:packed>>4;
                    if(!index && !row.opaque)continue;
                    const auto color=row.palette[index];
                    p.alpha+=sx.weight;p.red+=((color>>16)&255)*sx.weight;
                    p.green+=((color>>8)&255)*sx.weight;p.blue+=(color&255)*sx.weight;
                }
                destination[x]=p;
            }
        }
        constexpr unsigned denominator=320*260;
        for(unsigned y=0;y<height;++y) {
            const auto& span=vertical.cells[y];
            auto* destination=image.data()+std::size_t(y)*width;
            // Most enlarged rows lie wholly inside a single native row.
            if(span.size()==1) {
                if(!visible_rows[span[0].index])continue;
                const auto* source=horizontal_rows.data()+std::size_t(span[0].index)*width;
                for(unsigned x=0;x<width;++x) {
                    const auto& p=source[x];if(!p.alpha)continue;
                    const auto back=destination[x];const auto remaining=320-p.alpha;
                    const auto red=(p.red+((back>>16)&255)*remaining+160)/320;
                    const auto green=(p.green+((back>>8)&255)*remaining+160)/320;
                    const auto blue=(p.blue+(back&255)*remaining+160)/320;
                    destination[x]=0xff000000u|(red<<16)|(green<<8)|blue;
                }
                continue;
            }
            bool visible=false;for(auto sy:span)visible=visible || visible_rows[sy.index];
            if(!visible)continue;
            for(unsigned x=0;x<width;++x) {
                unsigned red=0,green=0,blue=0,alpha=0;
                for(auto sy:span)if(visible_rows[sy.index]) {
                    const auto& p=horizontal_rows[std::size_t(sy.index)*width+x];
                    alpha+=p.alpha*sy.weight;red+=p.red*sy.weight;
                    green+=p.green*sy.weight;blue+=p.blue*sy.weight;
                }
                if(!alpha)continue;
                // Premultiply coverage before filtering. Transparent palette
                // RGB must never leak into the disc at a generated edge.
                const auto back=destination[x];const unsigned remaining=denominator-alpha;
                red=(red+((back>>16)&255)*remaining+denominator/2)/denominator;
                green=(green+((back>>8)&255)*remaining+denominator/2)/denominator;
                blue=(blue+(back&255)*remaining+denominator/2)/denominator;
                destination[x]=0xff000000u|(red<<16)|(green<<8)|blue;
            }
        }
    }
};
}
