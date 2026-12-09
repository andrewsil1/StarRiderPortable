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
