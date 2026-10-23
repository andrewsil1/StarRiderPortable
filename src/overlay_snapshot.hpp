#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "display_geometry.hpp"

namespace sr {
namespace detail {
template<class Byte>
void composite_overlay(std::vector<std::uint32_t>& screen,
                       const std::vector<std::uint32_t>& video,
                       const Byte* bytes,const std::uint32_t* palette,bool opaque) {
    screen=video;
    if(screen.size()!=output_pixels)screen.assign(output_pixels,0xff000000u);
    for(int f=0;f<40960;++f) {
        const int x=(f/256)*2,y=f%256;
        const int c[2]={bytes[f]>>4,bytes[f]&15};
        for(int n=0;n<2;++n)if(c[n] || opaque) {
            const auto color=palette[c[n]];
            // Map the native pixel footprint directly into output rows.
            // Retain the inherited inclusive overlap and write order while
            // avoiding an oversized intermediate framebuffer.
            for(int py=output_row(y*2);py<output_row(y*2+3) && py<int(output_height);++py)
                for(int dx=0;dx<=2;++dx)if((x+n)*2+dx<int(output_width))
                    screen[py*output_width+(x+n)*2+dx]=color;
        }
    }
}
}

// A complete copy of the visible VGG state at a field boundary. Rendering this
// value never touches the live CPU, RAM, palette, PIA or DMA state. Transfer its
// ownership to the rendering thread before advancing the next emulated field.
class OverlaySnapshot {
    std::array<std::uint8_t,40960> bytes{};
    std::array<std::uint32_t,16> palette{};
    bool opaque=false;
    friend OverlaySnapshot capture_overlay();
public:
    void composite(std::vector<std::uint32_t>& screen,
                   const std::vector<std::uint32_t>& video) const {
        detail::composite_overlay(screen,video,bytes.data(),palette.data(),opaque);
    }
};
} // namespace sr
