#pragma once
#include <cstdint>
#include "vertical_counter.hpp"
namespace sr {
// Counter-block model with normalized (active-high) clear inputs. This does
// not reconstruct the upstream HSYNC/RC/U116/U117 rearm network. U106/U119's
// terminal decode and U118's double inversion are modeled without gate delays.
// Connecting the terminal output to the INCREMENT clock retains the behavioral
// candidate's interpretation; the long schematic route is still unverified.
// U63/U79/U64 use a shared positive-edge clock and asynchronous clear; only
// the nine used bits are retained.
class CounterRearmChain {
public:
    struct Inputs {
        bool timer_clock=false;
        bool timer_clear=false;
        bool vertical_clear=false;
    };
    struct Edges {
        bool timer_rise, timer_clear_changed, terminal_changed;
        bool increment_rise, vertical_clear_changed, vertical_changed, end_screen_changed;
    };
private:
    Inputs pins;
    unsigned timer=0;
    VerticalCounterPins vertical;
public:
    // This deterministic seed preserves the diagnostic's activation behavior;
    // it is not a claim about the hardware's power-on state.
    void begin(unsigned count=256) {
        pins={}; timer=0; vertical.begin(count);
    }
    // NAND decode: upper QD/QC/QB and lower QC. It first asserts at E4h,
    // rather than being an equality comparator. The reported terminal stop is
    // modeled by suppressing further counts there. Clear has priority.
    static constexpr bool terminal_decode(unsigned count) { return (count&0xe4)==0xe4; }
    Edges drive(Inputs next) {
        const auto previous=pins;
        const bool old_terminal=terminal_count(), old_increment=increment_high();
        const auto old_vertical=vertical.line();
        const bool old_blank=vertical.end_screen();
        const bool timer_rise=next.timer_clock && !previous.timer_clock;
        pins=next;
        if(pins.timer_clear) timer=0;
        else if(timer_rise && !old_terminal) timer=(timer+1)&255;
        const bool increment_rise=!old_increment && increment_high();
        // An edge while clear is held is consumed, not deferred to release.
        // Simultaneous clear assertion and clock rise resolve to clear. Analog
        // recovery/removal violations are outside this ideal digital model.
        vertical.drive(increment_high(),pins.vertical_clear);
        return {timer_rise, previous.timer_clear!=pins.timer_clear,
                old_terminal!=terminal_count(), increment_rise,
                previous.vertical_clear!=pins.vertical_clear,
                old_vertical!=vertical.line(), old_blank!=vertical.end_screen()};
    }
    unsigned timer_value() const { return timer; }
    unsigned line() const { return vertical.line(); }
    bool terminal_count() const { return terminal_decode(timer); }
    bool increment_high() const { return !terminal_count(); }
    bool end_screen() const { return vertical.end_screen(); }
    const Inputs &inputs() const { return pins; }
};

// Evidence-constrained diagnostic adapter, NOT a pin-exact reconstruction.
// Full-line timer clear and four timer pulses per E remain explicit hypotheses.
// RC thresholds, board rework, sub-E cadence and bottom-field phase are open.
class ObservedCounter {
    CounterRearmChain chain;
    unsigned previous_line=0, field=0;
    unsigned start_eighths=28, release_eighths=53;
public:
    static constexpr std::uint64_t field_period=1001000000ull;
    void begin(unsigned field_bit, bool later_reset=false) {
        chain.begin(); previous_line=0; field=field_bit;
        start_eighths=later_reset?30:28;
        release_eighths=later_reset?55:53;
    }
    void advance(std::uint64_t phase, std::uint64_t fields) {
        const auto frame_phase=(fields&1)*field_period+phase;
        const unsigned physical_line=unsigned(frame_phase*525/(2*field_period));
        const bool rearm=physical_line!=previous_line;
        previous_line=physical_line;
        const auto h8=phase*525*8;
        const bool reset=h8>=start_eighths*(2*field_period) &&
                         h8<release_eighths*(2*field_period);
        if(reset && !chain.inputs().vertical_clear) field^=128;
        // Keep the uncertain waveform generator separate from the counter
        // block. Rearm is a clear level held for this E opportunity, not a
        // direct request to increment the vertical counter.
        chain.drive({false,rearm,reset});
        if(!rearm) for(unsigned pulse=0;pulse<4;++pulse) {
            chain.drive({true,false,reset});
            chain.drive({false,false,reset});
        }
    }
    unsigned line() const { return chain.line(); }
    unsigned field_bit() const { return field; }
    bool end_screen() const { return chain.end_screen(); }
    bool reset_active() const { return chain.inputs().vertical_clear; }
    bool clock_high() const { return chain.increment_high(); }
    unsigned timer_value() const { return chain.timer_value(); }
    const CounterRearmChain &counter_signals() const { return chain; }
};
}


