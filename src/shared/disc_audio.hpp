#pragma once
#include <cstdint>

namespace sr {
// The disc carries 60000/1001 fields per second, two fields per picture.
// Keep those rates as a fraction: rounding to 60 Hz would desynchronize
// the original 48 kHz stereo track from the captured video over time.
inline constexpr unsigned ntsc_field_rate_numerator = 60000;
inline constexpr unsigned ntsc_rate_denominator = 1001;
inline constexpr unsigned fields_per_picture = 2;
inline constexpr unsigned ntsc_picture_rate_numerator = ntsc_field_rate_numerator / fields_per_picture;
inline constexpr int disc_audio_sample_rate_hz = 48000;
// FFmpeg timestamps in this interface are in 100 ns units, not the
// 100 ps units used for individual Manchester receiver stores.
inline constexpr int media_timestamp_ticks_per_second = 10'000'000;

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
        const unsigned divisor = fields ? ntsc_field_rate_numerator : ntsc_picture_rate_numerator;
        remainder += disc_audio_sample_rate_hz * ntsc_rate_denominator;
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
