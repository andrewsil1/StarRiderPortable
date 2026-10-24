#pragma once
namespace sr {
// Ideal digital vertical-address counter: rising-edge count and dominant
// asynchronous logical clear. Electrical polarity is normalized by the caller.
class VerticalCounterPins {
    unsigned count=256;
    bool clock=true, clear=false, blank=false;
    void decode() {
        if((count&254)==0) blank=false;
        else if((count&254)==16) blank=true;
    }
public:
    void begin(unsigned initial=256, bool initial_clock=true) {
        count=initial&511; clock=initial_clock; clear=blank=false; decode();
    }
    bool drive(bool next_clock, bool next_clear) {
        const bool rise=next_clock && !clock;
        clock=next_clock; clear=next_clear;
        if(clear) count=0;
        else if(rise) count=(count+1)&511;
        decode();
        return rise;
    }
    unsigned line() const { return count; }
    bool clock_high() const { return clock; }
    bool reset_active() const { return clear; }
    bool end_screen() const { return blank; }
};
}
