#include "../src/shared/vertical_counter.hpp"
#include "../src/shared/pia_fifo.hpp"
#include <iostream>
#include <stdexcept>

namespace {
void check(bool value, const char* why) {
    if (!value) throw std::runtime_error(why);
}

// Williams 16-8885 sheet 3: U80 A-D = VA7..VA10; its enables require
// VA11..VA13 low. VA6 (the low counter bit) and VA14 do not enter U80.
// /0 resets U107's blanking latch and /8 sets it. Exercise the latch history,
// including undecoded counts, rather than approximating Q as count >= 16.
bool decoded_blank(unsigned count, bool previous) {
    const bool va7=count & 2, va8=count & 4, va9=count & 8, va10=count & 16;
    const bool enabled=!(count & (32|64|128));
    if (enabled && !va7 && !va8 && !va9) return va10;
    return previous;
}
}

int main() {
    try {
        for (unsigned seed=0; seed<512; ++seed) {
            sr::VerticalCounterPins pins;
            pins.begin(seed, false);
            bool blank=decoded_blank(seed, false);
            for (unsigned edge=0; edge<1024; ++edge) {
                const auto count=(seed+edge)&511;
                check(pins.line()==count && pins.end_screen()==blank,
                      "Vertical decoder/latch differs from U80 pin wiring");
                pins.drive(false, false);
                check(pins.line()==count && pins.end_screen()==blank,
                      "Counter changed on a falling clock");
                pins.drive(true, false);
                blank=decoded_blank((count+1)&511, blank);
            }
            pins.drive(false, true);
            check(pins.line()==0 && !pins.end_screen(), "Async clear must reset count and decoded latch");
            pins.drive(true, true);
            pins.drive(true, false);
            check(pins.line()==0, "Clear release must not create a clock edge");
        }

        // CPU 16-8884 sheet 2: /END SCREEN enters U38 CA1. An edge sets the
        // PIA flag even while its IRQ is disabled; a control read preserves it,
        // and the data-register read acknowledges it. Enabling a pending flag
        // must assert IRQ without waiting for another raster edge.
        sr::Pia6821 pia;
        pia.c1(0, true);
        pia.write(1, 4); // Port A selected, falling edge, interrupt masked.
        pia.c1(0, false);
        check((pia.read(1)&128) && !pia.irq(0), "Masked CA1 edge must remain pending");
        pia.write(1, 5);
        check(pia.irq(0) && (pia.read(1)&128), "Enabling pending CA1 must assert IRQ");
        pia.read(0);
        check(!pia.irq(0) && !(pia.read(1)&128), "Port A must acknowledge CA1");
        pia.c1(0, true);
        check(!pia.irq(0), "Opposite raster edge must not assert falling-edge IRQ");
        pia.c1(0, false);
        check(pia.irq(0), "Next falling raster edge must reassert IRQ");
        pia.write(1, 1); // DDR selected: reading it is not an acknowledgement.
        pia.read(0);
        check(pia.irq(0), "DDR read must preserve pending CA1");
        pia.write(1, 5);
        pia.read(0);
        check(!pia.irq(0), "Restored data selection must permit acknowledgement");
        std::cout << "PASS schematic counter decode/latch, clear priority and masked CA1 acknowledgement\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
