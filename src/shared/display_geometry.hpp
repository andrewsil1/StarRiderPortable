#pragma once
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace sr {
inline constexpr unsigned output_width=640,output_height=480;
inline constexpr unsigned output_pixels=output_width*output_height;
// Native VGG memory remains 320x256. Preserve the calibrated framing of all
// 256 rows plus four rows of bottom margin; 260 is a viewport choice, not a
// ROM requirement or a count of active scanlines. These scalar conversions
// map half-native-row boundaries directly to the 480-row output.
inline constexpr unsigned vgg_viewport_rows=260;
inline constexpr unsigned legacy_bezel_rows=520;
inline constexpr unsigned display_aspect_width=4, display_aspect_height=3;
constexpr int output_row(int half_native_row) {
    // Round the projected boundary to the nearest destination row.
    return (half_native_row * int(output_height) + int(vgg_viewport_rows))
        / (2 * int(vgg_viewport_rows));
}
constexpr int vgg_half_row(unsigned output_y) {
    // In the other direction sample the center of each destination row.
    return int((2*output_y+1)*vgg_viewport_rows/output_height);
}
// Existing bezel artwork may retain its original 640x520 file dimensions.
// Convert once during loading, using nearest sampling so the magenta key is
// never blended into opaque artwork. Native 640x480 artwork needs no conversion.
inline std::vector<std::uint32_t> bezel_to_output(std::vector<std::uint32_t> source,unsigned height) {
    if((height!=output_height && height!=legacy_bezel_rows) || source.size()!=output_width*height)
        throw std::runtime_error("Cabinet bezel must be 640x480 or legacy 640x520");
    if(height==output_height)return source;
    std::vector<std::uint32_t> result(output_pixels);
    for(unsigned y=0;y<output_height;++y) {
        const auto row=(2*y+1)*height/(2*output_height);
        std::copy_n(source.data()+row*output_width,output_width,result.data()+y*output_width);
    }
    return result;
}
// Hosts compose into this current 4:3 viewport and letterbox other shapes.
struct DisplayViewport { unsigned x,y,width,height; };
constexpr DisplayViewport display_viewport(unsigned width,unsigned height) {
    unsigned w=width,h=height;
    if(static_cast<unsigned long long>(width)*display_aspect_height>static_cast<unsigned long long>(height)*display_aspect_width)
        w=height*display_aspect_width/display_aspect_height;
    else h=width*display_aspect_height/display_aspect_width;
    return {(width-w)/2,(height-h)/2,w,h};
}
}
