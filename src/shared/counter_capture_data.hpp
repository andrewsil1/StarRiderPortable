#pragma once
#include <array>
#include <cstdint>
namespace sr::capture_data {
// Measured counter-edge coordinates used by the raster timing approximation.
// Phase units match RasterClock; times are measured image centers, not exact pins.
struct ClockEdge { std::uint64_t phase; bool high; };
inline constexpr std::array<ClockEdge, 24> top_edges{{
    {38791,true},
    {3515426,false},
    {3814491,true},
    {7291126,false},
    {7590192,true},
    {11066827,false},
    {11440658,true},
    {15814490,false},
    {17197667,true},
    {21646264,false},
    {22898601,true},
    {26431311,false},
    {26692993,true},
    {30169628,false},
    {30468693,true},
    {34001403,false},
    {34300468,true},
    {37907945,false},
    {38150935,true},
    {41795795,false},
    {41982710,true},
    {45590187,false},
    {45758411,true},
    {49421962,false}
}};
inline constexpr std::uint64_t clear_start=14020097, clear_end=25833180, uncertainty=74766;
inline constexpr std::uint64_t low_width=261682;
}
