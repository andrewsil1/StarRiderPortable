#pragma once
#include <cstdint>
namespace sr {
// Williams 16-8885 sheet 3. This block starts AFTER the analog disc
// horizontal-sync separator: disk_h_n is its electrical output, not FIELD,
// composite sync, the generated monitor HSYNC, or a physical line number.
// Models digital pin propagation; electrical tolerances remain approximate.
class VggSyncInputs {
public:
    enum class Wiring { Printed, PhotographedRework };
    struct Pins { bool data, clear_n, preset117_n; };
private:
    Wiring wiring;
    bool q117=true, e_clock=false;
public:
    explicit VggSyncInputs(Wiring variant):wiring(variant) {}
    void begin(bool e=false) { q117=true; e_clock=e; }
    Pins drive(bool e,bool disk_h_n) {
        const bool rise=e && !e_clock;
        e_clock=e;
        // U117 first half: D2=disk_h_n, /PRE4=U113 pin4=!disk_h_n,
        // /CLR1 pulled high; CLK3=E. Preset dominates clock sampling.
        const bool preset_n=!disk_h_n;
        if(!preset_n) q117=true;
        else if(rise) q117=disk_h_n;
        // U111 pin1->2 inverts U117 Q5 on the long left-hand return.
        const bool request=!q117;
        return {request,wiring==Wiring::Printed ? request : preset_n,preset_n};
    }
    bool q117_level() const { return q117; }
    bool same_pins(const VggSyncInputs &other) const {
        return wiring==other.wiring && q117==other.q117 && e_clock==other.e_clock;
    }
    // U87 AND pins9,10->8: U101 Q6(pin2) and Q1(pin12).
    static constexpr bool stop_time(std::uint8_t u101) {
        return (u101 & 0x42)==0x42;
    }
};
}
