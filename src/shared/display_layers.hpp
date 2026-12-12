#pragma once
#include "overlay_snapshot.hpp"
#include "foreground_filter.hpp"
#include "bezel.hpp"
#include "rf_bundle.hpp"
#include <cmath>
#include <memory>
#include <optional>

namespace sr {
// Immutable presentation payload: device owners compose after their final
// viewport size is known, including resize after producer submission.
struct RfDisplayField {
    unsigned pan=0;
    bool expand=false;
    bool video_enabled=false;
};
struct RfDisplayPair {
    // Index by source line parity. Neither field may borrow pan or enable
    // values by querying a CPU that has already started the next field.
    std::array<RfDisplayField,2> field{};
};
struct DisplayLayers {
    std::vector<std::uint32_t> background;
    OverlaySnapshot overlay;
    std::shared_ptr<const std::vector<std::uint32_t>> bezel;
    bool hide_bezel=false;
    unsigned bezel_width=640,bezel_height=480;
    // Optional immutable decoded picture for direct D3D/GL/GLES sampling.
    // A queued field owns its source; the decoder may reuse its buffer immediately.
    std::shared_ptr<const std::vector<std::uint32_t>> disc_source;
    std::optional<RfDisplayPair> rf_pair;
    // Experimental rolling presentation: each parity keeps its own picture
    // and geometry. Null means that parity has no valid video to present.
    std::array<std::shared_ptr<const std::vector<std::uint32_t>>,2> rf_rolling_sources{};
    std::array<float,2> rf_light_gain{1.f,1.f};
    bool rf_rolling=false;
    ForegroundFilter foreground;
};
// Shift the main picture as a unit in the 624-column raster. Each VGG
// cell spans two columns. The score panels and mirror keep their own crop.
inline constexpr int rf_main_shift=20;
static_assert(rf_main_shift%2==0);

// The CPU compositor is a fallback and test reference. Hardware hosts
// normally keep the layers separate until the final viewport is known.
class DisplayCompositor {
    detail::CoverageOverlay coverage;
    BezelCache bezel;
    detail::ForegroundKernel kernel;
    using Color=std::array<float,4>;
    std::array<Color,320> filtered_row{};

    // Apply the vertical pass once per output row. Keep the two crops
    // separate at their seam and treat space left of the VGG as transparent.
    void filter_row(const std::vector<std::uint32_t>& ink,float y,bool main_view) {
        const auto taps=kernel.taps(y,true);
        filtered_row.fill({});
        for(int i=0;i<4;++i) {
            const int row=std::clamp(taps.first+i,main_view?16:181,main_view?180:255);
            for(int x=0;x<320;++x) {
                const auto pixel=ink[row*320+x];
                if(!pixel)continue;
                for(unsigned c=0;c<4;++c)
                    filtered_row[x][c]+=taps.weights[i]*((pixel>>(8*c))&255u);
            }
        }
    }
    std::uint32_t filtered_pixel(float x) const {
        const auto taps=kernel.taps(x,false);
        Color color{};
        for(int i=0;i<4;++i) {
            const int column=taps.first+i;
            if(column<0 || column>=320)continue;
            for(unsigned c=0;c<4;++c)color[c]+=taps.weights[i]*filtered_row[column][c];
        }
        std::uint32_t pixel=0;
        for(unsigned c=0;c<4;++c)pixel|=std::uint32_t(std::lround(color[c]))<<(8*c);
        return pixel;
    }
public:
    std::uint64_t bezel_revision() const {return bezel.revision();}
    void compose(const DisplayLayers& layers,unsigned width,unsigned height,
                 std::vector<std::uint32_t>& out) {
        if((!layers.rf_pair && layers.background.size()!=output_pixels) || !width || !height)
            throw std::runtime_error("Invalid layered display dimensions");
        out.resize(std::size_t(width)*height);
        if(layers.rf_pair) {
            std::vector<std::uint32_t> ink;
            layers.overlay.texture_pixels(ink);
            const bool soften=layers.foreground.active() && width>=312 && height>=240;
            if(soften)kernel.prepare(width,height,layers.foreground);
            for(unsigned y=0;y<height;++y) {
                const auto line=32+(2*y+1)*480/(2*height);
                const auto parity=line&1;
                const auto& field=layers.rf_pair->field[parity];
                const auto& source=layers.rf_rolling ? layers.rf_rolling_sources[parity] : layers.disc_source;
                if(source && source->size()!=media::RfBundle::width*media::RfBundle::height)
                    throw std::runtime_error("Invalid indexed picture dimensions");
                const bool main_view=line<362;
                const int shift=main_view?rf_main_shift:0;
                const bool expand=field.expand && main_view;
                const unsigned source_row=line+(expand?10:12);
                const unsigned overlay_row=16+(2*y+1)*240/(2*height);
                const bool panel_row=line>=362 && line<480;
                const float gain=layers.rf_light_gain[parity];
                if(soften)filter_row(ink,(float(y)+.5f)*240.f/height+16,main_view);
                for(unsigned x=0;x<width;++x) {
                    const int raster_x=(2*x+1)*624/(2*width);
                    const bool mirror=panel_row && raster_x>=184 && raster_x<436;
                    const float column=(float(x)+0.5f)*624.f/float(width)-0.5f+(mirror?48.f:60.f)-shift;
                    const float sx=expand ? column*0.5625f+514.75f-1.125f*field.pan : column*1.125f-49.75f;
                    constexpr int last=media::RfBundle::width-1;
                    std::uint32_t left=0,right=0;
                    float fraction=0;
                    if(source && field.video_enabled && sx>=0 && sx<last+1) {
                        const float sample=std::clamp(sx-0.5f,0.f,float(last));
                        const int first=int(sample);
                        const auto* row=source->data()+source_row*media::RfBundle::width;
                        left=row[first];right=row[std::min(first+1,last)];
                        fraction=sample-float(first);
                    }
                    const int overlay_x=6+raster_x/2-shift/2;
                    const auto over=soften ? filtered_pixel((float(x)+.5f)*312.f/width+6-shift/2) :
                        (overlay_x<0 ? 0u : ink[overlay_row*320+overlay_x]);
                    const unsigned opacity=over>>24;
                    auto pixel=0xff000000u;
                    for(unsigned shift:{0u,8u,16u}) {
                        const float a=float((left>>shift)&255u),b=float((right>>shift)&255u);
                        const float value=(a+fraction*(b-a))/255.f;
                        float faded=value;
                        if(gain<1.f) {
                            const float linear=(value<=.04045f ? value/12.92f : std::pow((value+.055f)/1.055f,2.4f))*gain;
                            faded=linear<=.0031308f ? 12.92f*linear : 1.055f*std::pow(linear,1.f/2.4f)-.055f;
                        }
                        pixel|=(((over>>shift)&255u)+unsigned(std::lround(faded*(255-opacity))))<<shift;
                    }
                    out[y*width+x]=pixel;
                }
            }
        } else {
            for(unsigned y=0;y<height;++y) {
                const auto sy=std::uint64_t(2*y+1)*output_height/(2*height);
                for(unsigned x=0;x<width;++x) {
                    const auto sx=std::uint64_t(2*x+1)*output_width/(2*width);
                    out[std::size_t(y)*width+x]=layers.background[sy*output_width+sx];
                }
            }
            layers.overlay.composite_coverage(out,width,height,coverage);
        }
        if(layers.hide_bezel)return;
        if(bezel.prepare(layers.bezel,layers.bezel_width,layers.bezel_height,width,height))bezel.composite(out);
    }
};
}
