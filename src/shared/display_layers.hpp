#pragma once
#include "overlay_snapshot.hpp"
#include "bezel.hpp"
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
    int disc_displacement=0;
    bool disc_expanded=false;
    bool disc_full_gpu=false;
    std::optional<RfDisplayPair> rf_pair;
    // Experimental rolling presentation: each parity keeps its own picture
    // and geometry. Null means that parity has no valid video to present.
    std::array<std::shared_ptr<const std::vector<std::uint32_t>>,2> rf_rolling_sources{};
    std::array<float,2> rf_light_gain{1.f,1.f};
    bool rf_rolling=false;
};
// The CPU compositor is a fallback and test reference. Hardware hosts
// normally keep the layers separate until the final viewport is known.
class DisplayCompositor {
    detail::CoverageOverlay coverage;
    BezelCache bezel;
public:
    std::uint64_t bezel_revision() const {return bezel.revision();}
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
        if(layers.hide_bezel)return;
        if(bezel.prepare(layers.bezel,layers.bezel_width,layers.bezel_height,width,height))bezel.composite(out);
    }
};
}
