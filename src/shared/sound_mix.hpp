#pragma once
#include <array>
namespace sr {
// Emulated effects in native FL, FR, BL, BR speaker order, before disc PCM.
using EffectsSample = std::array<float, 4>;
struct SoundMix {
    float disc_gain = 1;
    EffectsSample quad(float l, float r, const EffectsSample& effects = {}) const {
        // The disc has one channel per side, not four. Repeat each side
        // at both positions; keep the ROM-driven DAC gains independent.
        return {l*disc_gain+effects[0],r*disc_gain+effects[1],
                l*disc_gain+effects[2],r*disc_gain+effects[3]};
    }
    std::array<float, 2> stereo(float l, float r, const EffectsSample& effects = {}) const {
        const auto q=quad(l,r,effects);
        // Stereo hosts have no rear pair. Fold it into the same side at
        // half gain so duplicating disc PCM above does not double its level.
        constexpr float same_side_average = .5f;
        return {(q[0]+q[2])*same_side_average,(q[1]+q[3])*same_side_average};
    }
};
} // namespace sr
