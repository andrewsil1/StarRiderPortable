#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "display_geometry.hpp"
#include "coverage_overlay.hpp"

namespace sr {
namespace detail {
struct OverlayRowState {
    std::array<std::uint32_t,16> palette{};
    bool opaque=false;
};
class OverlayScanout;
template<class Byte>
void composite_overlay(std::vector<std::uint32_t>& screen,
                       const std::vector<std::uint32_t>& video,
                       const Byte* bytes,const std::uint32_t* palette,bool opaque,
                       const OverlayRowState* rows=nullptr) {
    screen=video;
    if(screen.size()!=output_pixels)screen.assign(output_pixels,0xff000000u);
    for(int f=0;f<40960;++f) {
        const int x=(f/256)*2,y=f%256;
        const int c[2]={bytes[f]>>4,bytes[f]&15};
        const auto* row_palette=rows?rows[y].palette.data():palette;
        const bool row_opaque=rows?rows[y].opaque:opaque;
        for(int n=0;n<2;++n)if(c[n] || row_opaque) {
            const auto color=row_palette[c[n]];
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

// A complete copy of the scanned VGG rows at a field boundary. Rendering this
// value never touches the live CPU, RAM, palette, PIA or DMA state. Transfer its
// ownership to the rendering thread before advancing the next emulated field.
class OverlaySnapshot {
    std::array<std::uint8_t,40960> bytes{};
    std::array<detail::OverlayRowState,256> rows{};
    friend OverlaySnapshot capture_overlay();
    friend class detail::OverlayScanout;
public:
    void texture_pixels(std::vector<std::uint32_t>& pixels) const {
        pixels.resize(320*260);
        std::fill(pixels.begin()+320*256,pixels.end(),0);
        for(unsigned y=0;y<256;++y)for(unsigned x=0;x<320;++x) {
            const auto packed=bytes[(x/2)*256+y];
            const auto index=(x&1)?packed&15:packed>>4;
            pixels[y*320+x]=(index || rows[y].opaque)?rows[y].palette[index]|0xff000000u:0;
        }
    }
    void composite_coverage(std::vector<std::uint32_t>& image,unsigned width,unsigned height,
                            detail::CoverageOverlay& renderer) const {
        renderer.composite(image,width,height,bytes.data(),rows.data());
    }
    void composite(std::vector<std::uint32_t>& screen,
                   const std::vector<std::uint32_t>& video) const {
        detail::composite_overlay(screen,video,bytes.data(),nullptr,false,rows.data());
    }
};

namespace detail {
// The ROM erases behind the beam and may redraw across a field boundary.
// Preserve each row at its scan time, including palette and zero-color opacity,
// so a later erase cannot remove pixels from the field already being displayed.
// This models row boundaries; DMA still commits atomically at completion.
class OverlayScanout {
    OverlaySnapshot scanned;
    unsigned previous_line=~0u;
    bool sampled=false;
public:
    void reset() {scanned={};previous_line=~0u;sampled=false;}
    bool has_rows() const {return sampled;}
    template<class Byte>
    void advance(unsigned line,const Byte* vram,const std::uint32_t* palette,bool opaque) {
        if(line==previous_line)return;
        previous_line=line;
        if(line>=256)return;
        for(unsigned x=0;x<160;++x)scanned.bytes[x*256+line]=std::uint8_t(vram[x*256+line]);
        std::copy_n(palette,16,scanned.rows[line].palette.begin());
        scanned.rows[line].opaque=opaque;
        sampled=true;
    }
    OverlaySnapshot snapshot() const {return scanned;}
};
}
} // namespace sr
