#pragma once
// Guest mixing ends at this interface. Queueing and draining belong to the
// platform audio clock, not to the ROM or the LaserDisc transport.
#include "build_config.hpp"
#include <cstdint>
#include <memory>
#include <span>
#include <string>
namespace sr::host {
#if SR_DIAGNOSTICS
struct AudioOutputStats {
        bool position_valid = false;
        std::uint64_t submitted_samples = 0, played_samples = 0, queued_samples = 0;
        unsigned active_buffers = 0, resets = 0, busy_slot_resets = 0;
        std::uint64_t clipped_samples = 0;
        std::uint64_t rendered_samples = 0;
        std::uint64_t busy_slot_waits = 0, completion_wait_timeouts = 0;
        // Observed zero owned buffers immediately before a later submission.
        // This is a starvation indicator, not a speaker-level underrun count.
        std::uint64_t observed_empty_queue_events = 0;
        double busy_slot_wait_ms = 0;
    };
#endif
struct AudioOutput {
    virtual ~AudioOutput() = default;
    // Signed 16-bit at 48 kHz, interleaved stereo or FL/FR/BL/BR quad.
    virtual unsigned channels() const { return 2; }
    // Copy before returning. Back pressure may
    // wait for completion but must never overwrite a device-owned buffer.
    virtual void submit(std::span<const short> samples) = 0;
    virtual void silence() = 0;
    virtual void drain() = 0;
#if SR_DIAGNOSTICS
    virtual AudioOutputStats stats() const = 0;
    virtual std::wstring device_name() const = 0;
#endif
};
std::unique_ptr<AudioOutput> make_audio_output();
} // namespace sr::host
