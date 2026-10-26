#pragma once
#include <cstdlib>
#include <stdexcept>
#include <string_view>
namespace sr {
enum class VideoFilter { automatic, cubic, bilinear, none };
constexpr VideoFilter default_video_filter(bool windows,bool arm) {
    return !windows && arm?VideoFilter::bilinear:VideoFilter::cubic;
}
// Keep headroom on ARM Linux: a zero rebase count alone does not prove every
// field is on time. Either complete filter can be explicitly selected anywhere.
constexpr VideoFilter resolve_video_filter(VideoFilter requested) {
    if(requested!=VideoFilter::automatic)return requested;
#ifdef _WIN32
    constexpr bool windows=true;
#else
    constexpr bool windows=false;
#endif
#if defined(__aarch64__) || defined(__arm__) || defined(_M_ARM64) || defined(_M_ARM)
    constexpr bool arm=true;
#else
    constexpr bool arm=false;
#endif
    return default_video_filter(windows,arm);
}
inline VideoFilter parse_video_filter(std::string_view value) {
    if(value=="auto")return VideoFilter::automatic;
    if(value=="cubic")return VideoFilter::cubic;
    if(value=="bilinear")return VideoFilter::bilinear;
    if(value=="none")return VideoFilter::none;
    throw std::invalid_argument("--video-filter: expected auto, cubic, bilinear or none");
}
enum class DiscSampling { current, split, full };
// Direct disc sampling is the production default. The process-local override preserves
// a reference path for diagnosis without changing persistent user settings.
inline DiscSampling disc_sampling_mode(VideoFilter filter=VideoFilter::automatic) {
    if(filter==VideoFilter::none)return DiscSampling::current;
    const char* value=std::getenv("STARRIDER_GPU_MODE");
    const std::string_view mode=value?value:"";
    if(mode.empty() || mode=="full")return DiscSampling::full;
    if(mode=="split")return DiscSampling::split;
    if(mode=="current")return DiscSampling::current;
    throw std::runtime_error("STARRIDER_GPU_MODE must be full, split or current");
}
}
