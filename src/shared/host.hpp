#pragma once
#include "sound_mix.hpp"
#include "core.hpp"
#include "disc_audio.hpp"
#include "display_layers.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <vector>

namespace sr::host {
using Deadline = std::chrono::steady_clock::time_point;

// Interfaces are borrowed by the frontend and called on their owning frontend
// thread. A separate board worker transfers copied fields to that thread.
// Implementations own device resources; no native handles cross this boundary.
struct Controls {
    virtual ~Controls() = default;
    virtual Input sample() = 0; // Return released controls when the window loses focus.
};
struct VideoSource {
    virtual ~VideoSource() = default;
    // Top-down 720×524 packed 0xAARRGGBB. Borrow valid until the next frame call.
    virtual const std::vector<std::uint32_t>& frame(int ordinal) = 0;
    virtual void prefetch_frame(int ordinal) = 0;
};
struct VideoOutput {
    virtual ~VideoOutput() = default;
    // Top-down 640 x 480 packed RGB. Copy before returning; the caller reuses it.
    // deadline is the earliest host presentation-release time, not a physical
    // display-completion deadline. A queued backend waits on its device owner;
    // a synchronous backend may wait here. Returns have backend-specific meaning.
    virtual void present_at(const std::vector<std::uint32_t>& pixels,
                            Deadline deadline, std::uint64_t field) = 0;
    // Live hosts preserve native overlay cells until their final viewport is
    // known. The default supports simple adapters with canonical-size output.
    virtual void present_layers_at(const DisplayLayers& layers,Deadline deadline,std::uint64_t field) {
        DisplayCompositor compositor;std::vector<std::uint32_t> pixels;
        compositor.compose(layers,output_width,output_height,pixels);
        present_at(pixels,deadline,field);
    }
    virtual void check_error() const = 0;
};
struct Waiter {
    virtual ~Waiter() = default;
    virtual void until(Deadline deadline) = 0;
};
} // namespace sr::host
