#pragma once
#include <array>
#include <cstdint>
namespace sr {
// VGG sheet 3, U115: pin 8=NAND(CLOCK INHIBIT,STOP TIME), then
// pin 6=NAND(12 MHz,pin 8). Pin 6 clocks U101 and U116's 6 MHz divider.
// All parameters are electrical levels; names do not imply active polarity.
// The PROM is a lookup table that acts like a state machine. Four bits of
// the last latched output and the divider bit select the next entry. The
// external gate can hold that latch (and thus E) without stopping 12 MHz.
class VggClockSequencer {
    static constexpr unsigned feedback_bits = 0x0f;
    static constexpr unsigned divider_address_bit = 0x10;
    static constexpr unsigned e_output_bit = 0x01;
    std::array<std::uint8_t,32> prom;
    std::uint8_t output=0;
    bool six=false, clock=true;
    std::uint64_t clocks=0;
public:
    struct Transition { bool latch_rise; std::uint8_t before,after; };
    explicit VggClockSequencer(std::array<std::uint8_t,32> image):prom(image) {}
    static constexpr bool gate(bool twelve,bool inhibit,bool stop_time) {
        return !twelve || (inhibit && stop_time);
    }
    void begin(std::uint8_t initial=0,bool divider=false,bool twelve=false) {
        output=initial;six=divider;clock=!twelve;clocks=0;
    }
    Transition drive(bool twelve,bool inhibit,bool stop_time) {
        const bool next=gate(twelve,inhibit,stop_time);
        const bool rise=next && !clock;
        const auto before=output;
        if(rise) {
            // U101 and U116 sample simultaneously. The PROM sees the OLD
            // latched feedback and OLD A4 divider level on this clock edge.
            output=prom[(output&feedback_bits)|(six?divider_address_bit:0)];
            six=!six;++clocks;
        }
        clock=next;
        return {rise,before,output};
    }
    std::uint8_t outputs() const {return output;}
    bool e() const {return output&e_output_bit;}
    bool divider6() const {return six;}
    bool latch_clock() const {return clock;}
    std::uint64_t latch_edges() const {return clocks;}
    bool same_pins(const VggClockSequencer &other) const {
        return output==other.output && six==other.six && clock==other.clock;
    }
};

// U116 second half: /PRE is pulled high; /CLR and D are explicit because the
// photographed rework separates /CLR from the printed same-net connection.
// This models device pins, not the as-yet untraced sync/request source.
class InhibitQualifier {
    bool q=false,clock=false;
public:
    void begin(bool e_bar=false) {q=false;clock=e_bar;}
    bool drive(bool e_bar,bool data,bool clear_n) {
        const bool rise=e_bar && !clock;clock=e_bar;
        if(!clear_n) q=false;
        else if(rise) q=data;
        return q;
    }
    bool level() const {return q;}
    bool same_pins(const InhibitQualifier &other) const {return q==other.q && clock==other.clock;}
};

// Local feedback closure only: E=U101 Q0; inverted E clocks the qualifier.
// External D,/CLR and STOP TIME remain INPUTS. Neither captured vertical
// clear nor VGG DMA busy is substituted for them without wiring evidence.
class QualifiedVggClock {
    VggClockSequencer sequencer;
    InhibitQualifier qualifier;
public:
    explicit QualifiedVggClock(std::array<std::uint8_t,32> image):sequencer(image) {}
    void begin(std::uint8_t initial=0,bool divider=false,bool twelve=false) {
        sequencer.begin(initial,divider,twelve);qualifier.begin(!sequencer.e());
    }
    void drive(bool twelve,bool stop_time,bool data,bool clear_n) {
        qualifier.drive(!sequencer.e(),data,clear_n);
        sequencer.drive(twelve,qualifier.level(),stop_time);
        // A new Q0 falling edge may qualify the inhibit request. The latch
        // clock is already high on that edge, so qualifying hold adds no
        // second rising edge. Re-evaluate the combinational gate explicitly.
        qualifier.drive(!sequencer.e(),data,clear_n);
        sequencer.drive(twelve,qualifier.level(),stop_time);
    }
    const VggClockSequencer &state() const {return sequencer;}
    bool inhibit() const {return qualifier.level();}
    bool same_pins(const QualifiedVggClock &other) const {
        return sequencer.same_pins(other.sequencer) && qualifier.same_pins(other.qualifier);
    }
};
}
