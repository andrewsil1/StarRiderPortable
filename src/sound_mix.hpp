#pragma once
#include <array>
namespace sr {
// Signal routing from the Williams supplement's Sound System block diagram.
// Gains are linear amplitudes supplied by a future analog attenuator model;
// this class deliberately does not assume that 6-bit hardware codes are linear.
struct SoundMix {
    float dac1_front = 0, dac1_rear = 0, dac2_front = 0, dac2_rear = 0;
    float disc_gain = 1;
    std::array<float, 4> quad(float disc_left, float disc_right, float dac1, float dac2) const {
        float front = dac1 * dac1_front + dac2 * dac2_front;
        float rear = dac1 * dac1_rear + dac2 * dac2_rear;
        return {disc_left * disc_gain + front, disc_right * disc_gain + front, disc_left * disc_gain + rear,
                disc_right * disc_gain + rear};
    }
    std::array<float, 2> stereo(float l, float r, float dac1, float dac2) const {
        auto q = quad(l, r, dac1, dac2);
        return {(q[0] + q[2]) * .5f, (q[1] + q[3]) * .5f};
    }
};
} // namespace sr
