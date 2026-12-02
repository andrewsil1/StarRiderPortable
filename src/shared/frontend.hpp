#pragma once
#include "host.hpp"
#include "video_background.hpp"
#include "disc_sampling.hpp"
#include "rf_bundle.hpp"
#include <algorithm>
#include <stdexcept>

namespace sr {
// Shared image pipeline. Host adapters decode and present; core geometry,
// overlay semantics and cabinet masking are identical on every platform.
class FieldRenderer {
    int frame_ = -1, displacement_ = 0;
    bool expanded_ = false;
    std::vector<std::uint32_t> background_ = std::vector<std::uint32_t>(640 * 480);
    detail::CoverageOverlay coverage_;
    bool retain_source_=false;
    std::shared_ptr<const std::vector<std::uint32_t>> source_;
  public:
    void retain_disc_source(bool enabled) {retain_source_=enabled;if(!enabled)source_.reset();}
    const auto& disc_source() const {return source_;}
    bool needs_background(const VideoRequest& r) const {
        return frame_ != r.frame || displacement_ != r.displacement || expanded_ != r.expanded;
    }
    const std::vector<std::uint32_t>& background_pixels() const {return background_;}
    void background(const std::vector<std::uint32_t>& decoded, const VideoRequest& r) {
        if (decoded.size() != 760 * 488) throw std::runtime_error("Invalid decoded video dimensions");
        if(retain_source_ && (!source_ || frame_!=r.frame))
            source_=std::make_shared<const std::vector<std::uint32_t>>(decoded);
        video_background(decoded, r, background_);
        frame_ = r.frame; displacement_ = r.displacement; expanded_ = r.expanded;
    }
    // Diagnostic full-raster preview only. RF cabinet road/rearview cropping
    // has a different coordinate map; don't apply the legacy Xvid calibration
    // or the fixed-size GPU textures to this frame.
    void preview_rf_raster(const std::vector<std::uint32_t>& decoded) {
        constexpr auto width = media::RfBundle::width, height = media::RfBundle::height;
        if (decoded.size() != std::size_t(width)*height)
            throw std::runtime_error("Invalid RF preview raster");
        for (int y=0; y<output_height; ++y) {
            const auto sy=(2*y+1)*height/(2*output_height);
            for (int x=0; x<output_width; ++x) {
                const auto sx=(2*x+1)*width/(2*output_width);
                background_[std::size_t(y)*output_width+x]=decoded[std::size_t(sy)*width+sx];
            }
        }
        source_.reset();
        frame_=-1;
    }
    void composite(std::vector<std::uint32_t>& pixels) {composite(pixels,capture_overlay());}
    void composite(std::vector<std::uint32_t>& pixels,const OverlaySnapshot& overlay) {
        pixels=background_;overlay.composite_coverage(pixels,640,480,coverage_);
    }
    static void cabinet(const std::vector<std::uint32_t>& pixels,
                        const std::vector<std::uint32_t>& bezel, bool debug,
                        std::vector<std::uint32_t>& output) {
        if(debug || bezel.size()!=pixels.size() || &output==&bezel) {output=pixels;return;}
        // Select each final pixel once. The previous copy-then-mask path wrote
        // the opaque bezel region twice and prevented a simple SIMD selection.
        output.resize(pixels.size());
        std::transform(pixels.begin(),pixels.end(),bezel.begin(),output.begin(),
            [](std::uint32_t pixel,std::uint32_t mask){return (mask&0xffffffu)==0xff00ffu?pixel:mask;});
    }
};
} // namespace sr
