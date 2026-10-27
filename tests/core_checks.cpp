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
        auto dry = m.stereo(.25f, -.5f, 1, 1);
        if (dry[0] != .25f || dry[1] != -.5f)
            throw std::runtime_error("Disc stereo routing");
        m.dac1_front = .5f;
        m.dac2_rear = .25f;
        auto q = m.quad(.1f, .2f, .8f, .4f);
        if (std::abs(q[0] - .5f) > .00001f || std::abs(q[1] - .6f) > .00001f ||
            std::abs(q[2] - .2f) > .00001f || std::abs(q[3] - .3f) > .00001f)
            throw std::runtime_error("Four-channel routing");
        std::cout << "Core and mixer checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
