#pragma once
#include "state_archive.hpp"
#include <array>
#include <functional>
#include <stdexcept>

namespace sr {
// license:BSD-3-Clause
// Control, gate and external-clock adaptation informed by MAME 6840ptm.cpp,
// copyright James Wallace; see ../../THIRD-PARTY-NOTICES.md.
// E-cycle model. The Star Rider sound adapter retains O-to-C feedback here.
// Measurement modes remain unsupported. One-shot suppresses subsequent pin
// pulses, not counter recycling or timeout IRQs (Motorola MC6840/D, p. 11).
// The programmable timer supplies the FIFO pop clocks, so output edges
// affect the waveform even when the 6809 is waiting to write a full FIFO.
struct Ptm6840 {
    std::array<unsigned, 3> control{1, 0, 0}, latch{65535, 65535, 65535}, counter = latch;
    std::array<bool, 3> output{}, fired{}, pin_level{}, gate{}, external_clock{};
    unsigned status = 0, seen = 0, msb = 0, lsb = 0, prescale = 0;
    std::function<void(int, bool)> pin;
    void checkpoint(StateArchive& a) {a(control,latch,counter,output,fired,pin_level,gate,external_clock,status,seen,msb,lsb,prescale);}
    void reset() {
        control = {1, 0, 0};
        latch = {65535, 65535, 65535};
        counter = latch;
        output = {};
        fired = {};
        status = seen = msb = lsb = prescale = 0;
        gate = external_clock = pin_level = {};
        // Reset is an electrical event even when the stored output was low.
        if (pin)
            for (int i = 0; i < 3; ++i)
                pin(i, false);
    }
    bool irq() const {
        for (int i = 0; i < 3; ++i)
            if ((status & (1 << i)) && (control[i] & 64))
                return true;
        return false;
    }
    void publish(int i, bool state) {
        if (pin_level[i] == state)
            return;
        pin_level[i] = state;
        if (pin)
            pin(i, state);
        // This board connects each O pin to its corresponding C pin. Count
        // the resulting falling edge through the same prescaler as any C input.
        set_clock(i, state);
    }
    void drive(int i, bool state) {
        if (output[i] == state)
            return;
        output[i] = state;
        const unsigned mode = (control[i] >> 3) & 7;
        const bool suppressed = (mode == 4 || mode == 6) && fired[i];
        publish(i, state && (control[i] & 128) && !suppressed);
    }
    void set_clock(int i, bool state) {
        const bool falling = external_clock[i] && !state;
        external_clock[i] = state;
        if (falling && !(control[i] & 2))
            clock(i);
    }
    void set_gate(int i, bool state) {
        const bool falling = gate[i] && !state;
        gate[i] = state;
        if (falling && !(control[0] & 1)) {
            counter[i] = latch[i];
            fired[i] = false;
            // As in MAME, gate reinitialization changes internal state; the
            // pin is updated by the next timed transition, not by this write.
            output[i] = false;
        }
    }
    void clock(int i) {
        if (control[0] & 1)
            return;
        unsigned mode = (control[i] >> 3) & 7;
        if (mode & 1)
            throw std::runtime_error("Unsupported 6840 gate measurement mode");
        bool single = mode == 4 || mode == 6;
        if (!single && gate[i])
            return;
        if (i == 2 && (control[2] & 1)) {
            if (++prescale < 8)
                return;
            prescale = 0;
        }
        // Zero is special in one-shot mode: no output pulse, but every
        // clock is still a timeout (MC6840/D single-shot mode, p. 11).
        if (single && latch[i] == 0) {
            counter[i] = 0;
            status |= 1 << i;
            seen &= ~(1 << i);
            fired[i] = true;
            drive(i, false);
            return;
        }
        if (single && !(control[i] & 4) && !output[i]) {
            if (!(control[i] & 4) && counter[i])
                --counter[i]; // High pulse lasts N clocks after the initial rising edge.
            drive(i, true);
            return;
        }
        bool expire = false;
        if (control[i] & 4) {
            unsigned lo = counter[i] & 255, hi = counter[i] >> 8;
            // Dual-byte output: low for M*(L+1) clocks, high for L+1.
            // Only the high-to-low transition completes an interrupt period.
            if (!output[i] && hi == 0)
                drive(i, true);
            if (lo == 0) {
                lo = latch[i] & 255;
                if (hi == 0)
                    expire = true;
                else if (--hi == 0)
                    drive(i, !output[i]);
            } else
                --lo;
            counter[i] = ((hi << 8) | lo) & 65535;
        } else {
            expire = counter[i] == 0;
            counter[i] = (counter[i] - 1) & 65535;
        }
        if (expire) {
            status |= 1 << i;
            seen &= ~(1 << i);
            counter[i] = latch[i];
            if (single) {
                fired[i] = true;
                drive(i, false);
            } else
                drive(i, !output[i]);
        }
    }
    void tick() {
        if (control[0] & 1)
            return;
        for (int i = 0; i < 3; ++i)
            if (control[i] & 2)
                clock(i);
    }

    void tick_fast() {
        if (control[0] & 1)
            return;
        // A regular 16-bit internal-clock channel decrements without changing
        // any observable pin or IRQ until zero. Keep the full path for zero,
        // one-shots, gate measurement, dual-byte mode and channel 3 division.
        // Dispatch channels in the usual order: a timeout can feed an O pin
        // back into its own C input and update the FIFO before the next channel.
        tick_internal_channel<0>();
        tick_internal_channel<1>();
        tick_internal_channel<2>();
    }

private:
    template<int I>
    void tick_internal_channel() {
        const unsigned c = control[I];
        if (!(c & 2))
            return;
        constexpr unsigned exceptional = 4 | 8 | 32 | (I == 2 ? 1 : 0);
        if (!(c & exceptional) && !gate[I] && counter[I] != 0)
            --counter[I];
        else
            clock(I);
    }

public:
    unsigned read(int r) {
        r &= 7;
        if (r == 0)
            return 0;
        if (r == 1) {
            seen |= status;
            return status | (irq() ? 128 : 0);
        }
        if (r & 1)
            return lsb;
        int i = (r - 2) / 2;
        lsb = counter[i] & 255;
        if (seen & (1 << i)) {
            status &= ~(1 << i);
            seen &= ~(1 << i);
        }
        return counter[i] >> 8;
    }
    void write(int r, unsigned v) {
        r &= 7;
        v &= 255;
        if (r < 2) {
            int i = r == 1 ? 1 : ((control[1] & 1) ? 0 : 2);
            unsigned old = control[i];
            control[i] = v;
            if (i == 0 && ((old ^ v) & 1)) {
                status = seen = 0;
                counter = latch;
                fired = {};
                if (v & 1)
                    for (int j = 0; j < 3; ++j) {
                        output[j] = false;
                        publish(j, false);
                    }
            }
            // MAME clears a disabled pin immediately, but enabling the pin
            // takes effect at the next timer transition.
            if (!(v & 128))
                publish(i, false);
        } else if (!(r & 1))
            msb = v;
        else {
            int i = (r - 3) / 2;
            latch[i] = (msb << 8) | v;
            status &= ~(1 << i);
            seen &= ~(1 << i);
            if (!(control[i] & 16) || (control[0] & 1)) {
                counter[i] = latch[i];
                fired[i] = false;
                const unsigned mode = (control[i] >> 3) & 7;
                if (mode == 4 || mode == 6)
                    output[i] = false; // Counter initialization rearms the pulse phase.
            }
        }
    }
};
} // namespace sr
