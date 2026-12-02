#pragma once

#include "rf_bundle.hpp"
#include <array>
#include <cstdint>
#include <stdexcept>

namespace sr::media {
// Receiver SRAM publication, after offline decoding. The address counter is
// shared across both board fields. Disc parity does not select an SRAM slot.
class RfManchesterRam {
public:
    using Tick = std::int64_t; // 100 ps units, on the emulated clock
    static constexpr unsigned addr_mask = receiver_sram_bytes - 1;
    // CLWINDOW clears the counter at vertical counts 8 and 9 of field A.
    // Field B appends after the last received byte, even if A was short.
    static constexpr unsigned first_clear_count = 8, last_clear_count = 9;

    void begin_field(const ManchesterField& field, Tick origin) {
        if (field.write_ticks.size() != field.length)
            throw std::invalid_argument("RF field has no write schedule");
        advance(origin);
        field_ = &field; // Immutable bundle data outlives this publication.
        origin_ = origin;
        next_ = 0;
    }

    template<class Observer>
    void advance(Tick now, Observer observe) {
        while (field_ && next_ < field_->length && origin_ + field_->write_ticks[next_] <= now) {
            const auto value = field_->bytes[next_];
            observe(origin_ + field_->write_ticks[next_], address_, value, memory_[address_]);
            memory_[address_] = value;
            if (!clear_) address_ = (address_ + 1) & addr_mask;
            ++next_;
        }
    }

    void advance(Tick now) {
        advance(now, [](Tick, unsigned, std::uint8_t, std::uint8_t) {});
    }

    static constexpr bool counter_clear(unsigned vertical, bool field) {
        return !field && (vertical == first_clear_count || vertical == last_clear_count);
    }

    void board_control(Tick now, unsigned vertical, bool field, bool window) {
        advance(now);
        set_lines_after_advance(counter_clear(vertical,field),window);
    }

    // Call only after servicing stores scheduled for this point in time.
    // A counter held clear cannot advance; repeating its reset each step
    // therefore has no effect while both pins are unchanged.
    void set_lines_after_advance(bool clear,bool window) {
        clear_=clear;
        if (clear_) address_=0;
        window_=window;
    }

    Tick next_write() const {
        return field_ && next_ < field_->length ? origin_ + field_->write_ticks[next_] : -1;
    }

    // Lose future input, but keep writes already due and preserve SRAM.
    void cut(Tick now) {
        advance(now);
        field_ = nullptr;
    }

    // WINDOW owns the bus during capture. Outside it, the ROM reads the
    // bytes already written, including an old tail after a short record.
    std::uint8_t read(Tick now, unsigned a, std::uint8_t unmapped) {
        if (window_) return unmapped;
        advance(now);
        return memory_[a & addr_mask];
    }

private:
    const ManchesterField* field_ = nullptr;
    std::array<std::uint8_t, receiver_sram_bytes> memory_{};
    Tick origin_ = 0;
    unsigned next_ = 0, address_ = 0;
    bool clear_ = false, window_ = false;
};
}
