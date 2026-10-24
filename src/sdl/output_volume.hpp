#pragma once
#include <algorithm>
#include <span>

namespace sr::linux_host {
// Host attenuation only: unity is bit-exact, and all signed PCM extrema fit.
inline void attenuate_output(std::span<const short> input,std::span<short> output,unsigned percent) {
    percent=std::min(percent,100u);
    std::transform(input.begin(),input.end(),output.begin(),[=](short sample) {
        return short(int(sample)*int(percent)/100);
    });
}
} // namespace sr::linux_host
