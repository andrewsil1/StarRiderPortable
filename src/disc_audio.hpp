#pragma once
#include <cstdint>

namespace sr {
// The compatibility path interprets one call as one source-frame period. Field
// playback passes the gate and seek state independently of command arrival.
struct DiscAudioField {
    bool enabled = false;
    bool transport_enabled = true;
    bool seek = false;
    // Pin-clock fields can end before the final 2 MHz integration cycle.
    // A nonzero count uses only completed sound samples, keeping disc PCM and
    // effects on the same timeline. Zero retains the historical field cadence.
    unsigned sample_count = 0;
};

struct DiscAudioCadence {
    unsigned remainder = 0;
    unsigned next(bool fields) {
        const unsigned divisor = fields ? 60000 : 30000;
        remainder += 48000 * 1001;
        const unsigned count = remainder / divisor;
        remainder %= divisor;
        return count;
    }
};

struct DiscAudioInterval {
    double start = 0;
    int rate = 0;
};
} // namespace sr
