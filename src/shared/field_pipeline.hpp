#pragma once
#include "core.hpp"
#include "ordered_worker.hpp"
#if SR_DIAGNOSTICS
#include <chrono>
#endif

// Separate board execution from presentation policy. A visual frame may be
// superseded on an overloaded host, but its input and board time were consumed.
namespace sr {
struct PreparedField {
    VideoRequest request;
    OverlaySnapshot overlay;
    std::vector<sr::EffectsSample> effects;
    bool startup_ready=false;
    SR_DIAGNOSTIC(double core_ms=0;)
    // Diagnostics travel with the field. Foreground observers must never read
    // live board state after the following job has been submitted.
    SR_DIAGNOSTIC(TimingState timing{}; MasterTimeState master{}; std::uint64_t sound_cycles=0;)
};
inline PreparedField prepare_field(const Input& input) {
    SR_DIAGNOSTIC(const auto began=std::chrono::steady_clock::now();)
    const auto request=tick(input);
    SR_DIAGNOSTIC(const auto done=std::chrono::steady_clock::now();)
    PreparedField result{request,capture_overlay(),take_sound_audio(),startup_ready()};
    SR_DIAGNOSTIC(result.core_ms=std::chrono::duration<double,std::milli>(done-began).count();)
    SR_DIAGNOSTIC(result.timing=timing_state();result.master=master_time_state();)
    return result;
}
using FieldWorker=OrderedWorker<Input,PreparedField>;
} // namespace sr
