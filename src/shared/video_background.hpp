#pragma once
#include "core.hpp"
#include <algorithm>

namespace sr {
// The capture has a wide road image above row 336 and a separate rear-view
// image below it. These capture-to-bezel coordinates are a visual calibration,
// not a reconstruction of the analog expander. Keep the road's steering crop
// independent of the fixed rear-view window.
struct DiscGeometry {
    static constexpr int split_row=336;
    static constexpr int mirror_left=199, mirror_right=432;
    static constexpr int road_top=output_row(25),road_bottom=output_row(361);
    static constexpr int mirror_top=output_row(362), mirror_bottom=output_row(481);
    static constexpr int mirror_source_left=219, mirror_source_width=301;
};
// Compatibility path for the older media profile. The current RF presenter
// uses per-field capture geometry in the shader instead of resizing to fit.
inline void video_background(const std::vector<std::uint32_t> &video, const VideoRequest &request,
                             std::vector<std::uint32_t> &background) {
    background.assign(output_pixels,0xff000000u);
    // Retain the upper image's expansion, displacement and clipping. It is a
    // moving window into the source, never a fit of the complete road width.
    for(int y=DiscGeometry::road_top;y<DiscGeometry::road_bottom;++y) {
        const int row=vgg_half_row(y)-25;
        const int origin=request.displacement;
        const int stretch=request.expanded?2:1;
        const int first=std::clamp(origin,0,640),last=std::clamp(origin+760*stretch,0,640);
        if(first>=last) continue;
        const auto *source=video.data()+row*760;
        auto *destination=background.data()+y*640;
        if(stretch==1) std::copy_n(source+first-origin,last-first,destination+first);
        else for(int dx=first;dx<last;++dx) destination[dx]=source[(dx-origin)/2];
    }
    // Fit the lower disc image to the central bezel opening only; the side
    // panels belong to VGG graphics. In the 640x480 composition this 233/301
    // horizontal scale makes the captured ~125x105 Williams ring near-circular.
    // Pixel-center nearest sampling keeps this consistent with the host filter.
    constexpr int width=DiscGeometry::mirror_right-DiscGeometry::mirror_left;
    std::array<int,width> source_x{};
    for(int x=0;x<width;++x)
        source_x[x]=DiscGeometry::mirror_source_left+(2*x+1)*DiscGeometry::mirror_source_width/(2*width);
    for(int y=DiscGeometry::mirror_top;y<DiscGeometry::mirror_bottom;++y) {
        const auto *source=video.data()+(DiscGeometry::split_row+vgg_half_row(y)-362)*760;
        auto *destination=background.data()+y*640+DiscGeometry::mirror_left;
        for(int x=0;x<width;++x)destination[x]=source[source_x[x]];
    }
}
}
