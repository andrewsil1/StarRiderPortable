#include "sound_board.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
void check(bool v, const char *what) {
    if (!v)
        throw std::runtime_error(what);
}
int main(int argc, char **argv) {
    try {
        sr::Pia6821 pia;
        pia.write(0, 0xf0);
        pia.write(1, 7);
        pia.write(0, 0xa5);
        pia.set_input(0, 0x5a);
        check(pia.read(0) == 0xaa, "PIA DDR and input merge");
        pia.c1(0, false);
        pia.c1(0, true);
        check(pia.irq(0), "PIA rising IRQ");
        check(pia.read(1) & 128, "PIA IRQ flag");
        pia.read(0);
        check(!pia.irq(0), "PIA data-read acknowledges IRQ");
        sr::Fifo2812 f;
        for (unsigned n = 0; n < 32; ++n)
            f.load(n + 1);
        check(f.full() && f.output() == 1 && f.flag(), "FIFO load/ripple/flags");
        f.pop_pin(true);
        check(!f.valid() && f.count() == 31 && f.output() == 1, "FIFO pop rising retains DAC");
        f.pop_pin(false);
        check(f.output() == 2 && f.valid(), "FIFO pop falling advances DAC");
        for (int n = 0; n < 31; ++n)
            f.strobe();
        check(!f.count() && f.output() == 32, "FIFO empty holds DAC");
        sr::Ptm6840 p;
        p.write(1, 1);
        p.write(0, 0xc3);
        p.write(2, 0);
        p.write(3, 9);
        p.write(0, 0xc2);
        for (int n = 0; n < 9; ++n)
            p.tick();
        check(!p.output[0], "PTM before expiry");
        p.tick();
        check(p.output[0] && p.irq(), "PTM period and IRQ");
        p.read(2);
        check(p.irq(), "PTM IRQ requires status read");
        check(p.read(1) & 129, "PTM status");
        p.read(2);
        check(!p.irq(), "PTM IRQ acknowledge ordering");
        p.reset();
        p.write(1, 1);
        p.write(0, 0xc7);
        p.write(2, 2);
        p.write(3, 2);
        p.write(0, 0xc6);
        for (int n = 0; n < 6; ++n)
            p.tick();
        check(p.output[0] && !p.irq(), "PTM dual-byte low phase ends without IRQ");
        for (int n = 0; n < 3; ++n)
            p.tick();
        check(!p.output[0] && p.irq(), "PTM dual-byte full period IRQ");
        p.reset();
        p.write(1, 1);
        p.write(0, 0xe3);
        p.write(2, 0);
        p.write(3, 9);
        p.write(0, 0xe2);
        p.tick();
        check(p.output[0], "PTM one-shot initial rising edge");
        for (int n = 0; n < 8; ++n)
            p.tick();
        check(p.output[0], "PTM one-shot pulse duration");
        p.tick();
        check(!p.output[0] && p.irq(), "PTM one-shot falling edge and IRQ");
        for (int n = 0; n < 20; ++n)
            p.tick();
        check(!p.output[0], "PTM one-shot remains stopped");
        check(sr::SoundBoard::attenuation(63) == 1 && sr::SoundBoard::attenuation(62) > .8 &&
                  sr::SoundBoard::attenuation(0) < .1,
              "Resistor attenuation law");
        if (argc > 1) {
            sr::SoundBoard board(argv[1]);
            if (argc > 2)
                board.trace.open(argv[2]);
            board.run(2000000);
            std::cout << "Boot PC=" << std::hex << board.program_counter() << std::dec
                      << " loads=" << board.stats.loads[0] << ',' << board.stats.loads[1] << '\n';
            board.take_audio();
            board.diagnostic();
            board.run(6000000);
            auto audio = board.take_audio();
            double peak = 0, energy = 0;
            for (auto s : audio) {
                peak = std::max(peak, std::abs(double(s[0])));
                energy += s[0] * s[0];
            }
            std::cout << "Diagnostic PC=" << std::hex << board.program_counter() << std::dec
                      << " loads=" << board.stats.loads[0] << ',' << board.stats.loads[1]
                      << " transitions=" << board.stats.transitions[0] << ',' << board.stats.transitions[1]
                      << " samples=" << audio.size() << " peak=" << peak
                      << " rms=" << std::sqrt(energy / audio.size()) << " stalls=" << board.stats.stalls
                      << '\n';
            check(audio.size() == 144000, "48k rational clock");
            check(board.stats.loads[0] > 100 && board.stats.loads[1] > 100,
                  "Actual ROM diagnostic feeds both DACs");
            check(peak > .001, "Actual ROM diagnostic produces audio");
            board.reset_line(true);
            check(board.fifo[0].count() == 0 && board.fifo[0].output() == 0, "Board reset clears FIFO/DAC");
            board.ptm.write(1, 1);
            board.ptm.write(0, 0x83);
            board.ptm.write(2, 0);
            board.ptm.write(3, 19);
            board.ptm.write(0, 0x82);
            for (unsigned n = 0; n < 32; ++n)
                board.write(0xc780, n);
            // Direct device access is immediate; stretched CPU transactions are
            // covered across exact horizons/reset in mame_sound_checks.
            board.read(0xc200);
            board.write(0xc780, 99);
            check(board.fifo[0].count() == 32 && board.fifo[0].output() == 1,
                  "Direct FIFO device load after strobe");
            board.read(0xc200);
            check(board.fifo[0].output() == 2 && board.fifo[0].valid(),
                  "FIFO read strobe with PD low");
            board.read(0xc200);
            check(board.fifo[0].output() == 3, "FIFO successive read strobe advances retained DAC");
        }
        std::cout << "Sound checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}

