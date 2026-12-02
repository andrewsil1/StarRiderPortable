#pragma once
namespace sr {
// Ideal digital vertical-address counter: rising-edge count and dominant
// asynchronous logical clear. Electrical polarity is normalized by the caller.
class VerticalCounterPins {
    // The nine-bit counter wraps at 512, but the blanking latch decodes
    // only V1..V7. V0 (adjacent counts) and V8 do not affect that decode.
    static constexpr unsigned counter_mask = 0x1ff;
    static constexpr unsigned blanking_decode_mask = 0xfe;
    static constexpr unsigned blanking_start = 16;
    static constexpr unsigned initial_line = 256;
    unsigned count=initial_line;
    bool clock=true, clear=false, blank=false;
    void decode() {
        if((count&blanking_decode_mask)==0) blank=false;
        else if((count&blanking_decode_mask)==blanking_start) blank=true;
    }
public:
    void begin(unsigned initial=initial_line, bool initial_clock=true) {
        count=initial&counter_mask; clock=initial_clock; clear=blank=false; decode();
    }
    bool drive(bool next_clock, bool next_clear) {
        const bool rise=next_clock && !clock;
        clock=next_clock; clear=next_clear;
        if(clear) count=0;
        else if(rise) count=(count+1)&counter_mask;
        decode();
        return rise;
    }
    unsigned line() const { return count; }
    bool clock_high() const { return clock; }
    bool reset_active() const { return clear; }
    bool end_screen() const { return blank; }
};
}
