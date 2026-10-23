#pragma once
#include <cstdint>
#include <stdexcept>
namespace sr {
// Explicit synthetic separator output at 24 MHz. 525 lines / two fields;
// six equalizing, six serration, six equalizing half-lines per field.
// Rational thirds of a tick retain H=800800/525 master ticks
// (63.555... us); half-lines alternate integer tick lengths.
// Widths and phase describe test inputs, not measured board waveforms.
struct SyntheticDiscSync {
    unsigned width=112,phase=0; bool vertical=true,loss=false,disabled=false;
    bool operator()(std::uint64_t tick) const {
        if(disabled) return true;
        if(loss && tick>=400400 && tick<800800) return true;
        const auto t=(tick+800800-phase%800800)%800800;
        const auto field=(t%400400)*3;
        if(vertical && field<18*2288) {
            const auto half=field/2288,within=field%2288;
            const unsigned pulse=half>=6 && half<12 ? 2288-width*3 : (width*3+1)/2;
            return within>=pulse;
        }
        return (t*3)%4576>=width*3;
    }
};
}
