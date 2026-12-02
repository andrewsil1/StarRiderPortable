#include "core.hpp"
#include "sound_mix.hpp"
#include "timing.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
int main() {
    try {
        sr::FrameCadence cadence;
        std::int64_t ns = 0;
        for (int n = 0; n < 1080000; ++n)
            ns += cadence.next().count();
        if (ns != 36036000000000ll)
            throw std::runtime_error("Long-run rational frame cadence");
        sr::FrameCadence fields(true);
        ns = 0;
        for (int n = 0; n < 2160000; ++n)
            ns += fields.next().count();
        if (ns != 36036000000000ll)
            throw std::runtime_error("Long-run rational field cadence");
        sr::DiscSampleClock sample_clock;
        std::uint64_t consumed = 0;
        for (int frame = 0; frame < 30000; ++frame) {
            auto next = std::uint64_t(frame + 1) * 48000 * 1001 / 30000;
            auto count = unsigned(next - consumed);
            auto start = sample_clock.begin(frame, 1, std::int64_t(frame) * 1001 * 10000000 / 30000, count);
            if (start != double(consumed))
                throw std::runtime_error("Normal-speed source samples must remain continuous");
            consumed = next;
        }
        if (std::abs(sample_clock.begin(100, 4, 10000000, 1601) - 48000) > 1e-8 ||
            std::abs(sample_clock.begin(104, 4, 0, 1602) - 54404) > 1e-8)
            throw std::runtime_error("Seek / speed source sample clock");
        sample_clock.begin(104, 0, 0, 1601);
        if (std::abs(sample_clock.begin(104, 1, 20000000, 1602) - 96000) > 1e-8)
            throw std::runtime_error("Resume repositions disc samples");
        sr::SoundMix m;
        if(m.stereo(.25f,-.5f)!=std::array<float,2>{.25f,-.5f})
            throw std::runtime_error("Disc stereo routing");
        const sr::EffectsSample effects{.125f,.25f,-.0625f,-.125f};
        if(m.quad(0,0,effects)!=effects ||
           m.stereo(.25f,-.5f,effects)!=std::array<float,2>{.28125f,-.4375f})
            throw std::runtime_error("Independent effects lanes and stereo fold");
        std::cout << "Core and mixer checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
