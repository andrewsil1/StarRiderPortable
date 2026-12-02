#pragma once
#include "build_config.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <vector>
#include <stdexcept>
#include <algorithm>
#include "display_layers.hpp"

// Pure scheduling policy. Caller serializes access. Every pixel buffer is
// allocated once; ownership swaps prevent the consumer seeing a mutable image.
// This queue bounds the age of host work. Dropping an obsolete snapshot
// doesn't undo its display-independent CPU, audio or transport work.
class PresentationMailbox {
  public:
    using Clock = std::chrono::steady_clock;
    static constexpr auto maximum_age = std::chrono::milliseconds(50);
    struct Frame {
        std::vector<std::uint32_t> pixels = std::vector<std::uint32_t>(640 * 480);
        Clock::time_point due{};
        std::uint64_t field = 0;
        std::shared_ptr<const sr::DisplayLayers> layers;
    };

#if SR_DIAGNOSTICS
    std::uint64_t replaced = 0, expired = 0, submitted = 0;
    unsigned high_water = 0;
    Clock::duration maximum_observed_age{};

#endif
    std::size_t size() const { return count; }
    Clock::time_point next_due() const { return frames[head].due; }
    void push(const std::vector<std::uint32_t>& pixels, Clock::time_point due,
              std::uint64_t field,std::shared_ptr<const sr::DisplayLayers> layers={}) {
        if (!layers && pixels.size() != 640 * 480)
            throw std::runtime_error("Invalid presentation image size");
        if (have_due && due < last_due)
            throw std::runtime_error("Presentation deadlines must be nondecreasing");
        last_due = due;
        have_due = true;
        if (count == frames.size()) {
            head = (head + 1) % frames.size();
            --count;
            SR_DIAGNOSTIC(++replaced;)
        }
        auto& f = frames[(head + count) % frames.size()];
        if(!layers)std::copy(pixels.begin(), pixels.end(), f.pixels.begin());
        f.layers=std::move(layers);
        f.due = due;
        f.field = field;
        ++count;
        SR_DIAGNOSTIC(++submitted;)
        SR_DIAGNOSTIC(if (count > high_water) high_water = unsigned(count);)
    }
    bool take_due(Clock::time_point now, Frame& active) {
        bool selected = false;
        while (count && frames[head].due <= now) {
            auto& frame = frames[head];
            SR_DIAGNOSTIC(maximum_observed_age = std::max(maximum_observed_age, now - frame.due);)
            if (now - frame.due > maximum_age) {
                SR_DIAGNOSTIC(++expired;)
            } else {
                SR_DIAGNOSTIC(if (selected) ++replaced;)
                std::swap(frame, active);
                selected = true;
            }
            head = (head + 1) % frames.size();
            --count;
        }
        return selected;
    }
  private:
    std::array<Frame, 2> frames;
    std::size_t head = 0, count = 0;
    Clock::time_point last_due{};
    bool have_due = false;
};
