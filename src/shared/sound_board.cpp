#include "sound_board.hpp"
#include "disc_audio.hpp"
#include "board_clock.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>

namespace sr {
namespace {
constexpr double unsigned_dac_midpoint = 128.0;
// Approximation of the coupling capacitor's high-pass response,
// not a measurement of the cabinet amplifier.
constexpr double ac_coupling_feedback = .998692;
constexpr double effects_mix_gain = .18; // Cabinet level has not been calibrated.
constexpr double attenuation_input_ohms = 4700;
constexpr double attenuation_bias_ohms = 39000;
constexpr double attenuation_bias_paths = 2;
}
SoundBoard::SoundBoard(const std::filesystem::path &assets) {
    fast_timer = std::getenv("SR_EXPERIMENT_FAST_PTM") != nullptr;
    std::ifstream input(assets / "roms/R27U11.ROM", std::ios::binary);
    std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input), {}};
    if (bytes.size() != rom.size())
        throw std::runtime_error("Sound ROM must be 8192 bytes: R27U11.ROM");
    std::copy(bytes.begin(), bytes.end(), rom.begin());
    cpu.read = [this](std::uint16_t a, mame::Cpu::Access) { return std::uint8_t(cpu_read(a)); };
    cpu.write = [this](std::uint16_t a, std::uint8_t v) { cpu_write(a, v); };
    cpu.cycle = [this] { tick(); update_lines(); };
    SR_DIAGNOSTIC(cpu.instruction = [this](std::uint16_t) { ++stats.instructions; };)
    // The command crosses from the host PIA's port B to the sound PIA's
    // port A ($C080). CA1 strobes the command; the return line acknowledges
    // it to the host. These are separate from the FIFO-to-DAC signals.
    host.port = [this](int side, unsigned v) {
        if (side == 1) {
            command.set_input(0, v);
            SR_DIAGNOSTIC(++stats.commands;)
        }
    };
    host.c2_output = [this](int side, bool v) {
        if (side == 1)
            command.c1(0, v);
    };
    command.c2_output = [this](int side, bool v) {
        if (side == 0)
            host.c1(1, v);
    };
    reset_control.c2_output = [this](int side, bool v) {
        if (side == 0)
            reset_line(v);
    };
    status.port = [this](int, unsigned) { update_status(); };
    ptm.pin = [this](int n, bool level) {
        if (n < 2) {
            fifo[n].pop_pin(level);
            SR_DIAGNOSTIC(++stats.transitions[n];)
            update_status();
        }
    };
    update_status();
    cpu.reset();
}
void SoundBoard::reset_line(bool asserted) {
    if (asserted == held)
        return;
    held = asserted;
    if (asserted) {
        ptm.reset();
        command.reset();
        status.reset();
        for (auto &f : fifo) {
            f.reset();
            f.pop_pin(false); // PTM reset drives the connected PD inputs low.
        }
        pending.reset();
        update_status();
    } else
        cpu.reset();
}
void SoundBoard::update_status() {
    // FIFO data can change on load, either PD edge, or reset. Recompute the
    // analog mix at those bus events rather than on every 2 MHz E cycle.
    signal_dirty = true;
    unsigned bits = 0x44; // Unpopulated third FIFO's flag and ready lines pulled up.
    for (unsigned n = 0; n < 2; ++n) {
        if (fifo[n].flag())
            bits |= 1 << n;
        if (fifo[n].valid())
            bits |= 1 << (n + 4);
        if (fifo[n].input_busy())
            bits |= n ? 128 : 8;
    }
    const unsigned mask = status.pins(0);
    status.set_input(1, bits | (mask & 0x77));
    status.c1(0, ((bits | mask) & 7) == 7);
    status.c2(0, ((bits | mask) & 0x70) == 0x70);
}
// These ranges mirror the board's partial address decoding. For example,
// the timer occupies eight registers repeated across its selected region.
unsigned SoundBoard::read(unsigned a) {
    a &= 65535;
    if (a >= 0xe000)
        return rom[a - 0xe000];
    if (a >= 0xd000 && a < 0xd800)
        return ram[a - 0xd000];
    if (a >= 0xc000 && a < 0xc080)
        return ptm.read(a & 7);
    if (a >= 0xc080 && a < 0xc100)
        return command.read(a & 3);
    if (a >= 0xc580 && a < 0xc600)
        return status.read(a & 3);
    if ((a >= 0xc200 && a < 0xc300) || (a >= 0xc380 && a < 0xc580) || (a >= 0xc700 && a < 0xc800))
        write(a, 255);
    return 255;
}
void SoundBoard::write(unsigned a, unsigned v) {
    a &= 65535;
    v &= 255;
    if (a >= 0xd000 && a < 0xd800) {
        ram[a - 0xd000] = static_cast<unsigned char>(v);
        return;
    }
    if (a < 0xc000 || a >= 0xc800)
        return;
    SR_DIAGNOSTIC(if (trace)
        trace << elapsed_cycles << ',' << program_counter() << ',' << a << ',' << v << '\n';)
    if (a < 0xc080)
        ptm.write(a & 7, v);
    else if (a < 0xc100)
        command.write(a & 3, v);
    else if (a >= 0xc200 && a < 0xc300) {
        fifo[(a - 0xc200) / 128].strobe();
        update_status();
    } else if (a >= 0xc380 && a < 0xc580) {
        gain[(a - 0xc380) / 128] = v & 63;
        signal_dirty = true;
    } else if (a >= 0xc580 && a < 0xc600)
        status.write(a & 3, v);
    else if (a >= 0xc700) {
        const unsigned n = a >= 0xc780 ? 0 : 1;
        fifo[n].load(v);
        SR_DIAGNOSTIC(++stats.loads[n];)
        update_status();
    }
}
float SoundBoard::attenuation(unsigned code) {
    // Sheet 3: fixed 39k bias pair, then Q0..Q5 select paired shunts to +5/GND
    // of 20k,10k,4.7k,2.2k,1k,470 ohms. A low bit enables its PNP/7407 pair.
    // R50=4.7k feeds the node; assume the 4.7k summing path is an AC ground.
    // Ideal switches, normalized to code 63; cabinet calibration is still open.
    static constexpr double shunt_ohms[] = {20000, 10000, 4700, 2200, 1000, 470};
    static const auto table = [] {
        std::array<float, 64> result{};
        for (unsigned c = 0; c < 64; ++c) {
            double conductance = 1.0 / attenuation_input_ohms + attenuation_bias_paths / attenuation_bias_ohms;
            for (unsigned n = 0; n < 6; ++n)
                if (!(c & (1 << n)))
                    conductance += attenuation_bias_paths / shunt_ohms[n];
            // The loading forms a voltage divider with R50. The numerator
            // normalizes that divider to one when all switched shunts are off.
            result[c] = float((attenuation_bias_paths + attenuation_bias_paths * attenuation_input_ohms / attenuation_bias_ohms)
                              / (1 + attenuation_input_ohms * conductance));
        }
        return result;
    }();
    return table[code & 63];
}
void SoundBoard::tick() {
    if (fast_timer) ptm.tick_fast();
    else ptm.tick();
    ++elapsed_cycles; SR_DIAGNOSTIC(stats.cycles=elapsed_cycles;)
    if (signal_dirty) {
        const double d1 = (int(fifo[0].output()) - unsigned_dac_midpoint) / unsigned_dac_midpoint;
        const double d2 = (int(fifo[1].output()) - unsigned_dac_midpoint) / unsigned_dac_midpoint;
        // With W4 fitted and W3 open, DAC 1 feeds the right speakers
        // and DAC 2 the left. Each has its own front and rear latch.
        dac_signal = {effects_mix_gain*d2*attenuation(gain[2]), effects_mix_gain*d1*attenuation(gain[0]),
                      effects_mix_gain*d2*attenuation(gain[3]), effects_mix_gain*d1*attenuation(gain[1])};
        signal_dirty = false;
    }
    // Integrate held DAC levels exactly over 48 kHz sample boundaries using a
    // rational phase accumulator. CPU bus effects occur at E-cycle boundaries.
    unsigned units = disc_audio_sample_rate_hz;
    while (units) {
        const unsigned part = std::min(units, board_clock::sound_e_hz - phase);
        for (unsigned n = 0; n < dac_signal.size(); ++n)
            area[n] += dac_signal[n] * part;
        phase += part;
        units -= part;
        if (phase == board_clock::sound_e_hz) {
            sr::EffectsSample sample;
            for (unsigned n = 0; n < dac_signal.size(); ++n) {
                const double x = area[n] / board_clock::sound_e_hz;
                // Approximate AC coupling; cabinet-level calibration is pending.
                filtered[n] = x - previous[n] + ac_coupling_feedback * filtered[n];
                previous[n] = x;
                sample[n] = float(filtered[n]);
                area[n] = 0;
            }
            audio.push_back(sample);
            phase = 0;
        }
    }
}
void SoundBoard::update_lines() {
    cpu.set_line(mame::Cpu::Line::Firq,command.irq(0));
    cpu.set_line(mame::Cpu::Line::Irq,ptm.irq() || command.irq(1) || status.irq(0) || status.irq(1));
}
unsigned SoundBoard::cpu_read(unsigned a) {
    unsigned v;
    // These board decoders strobe on reads as well as writes. Intercept the
    // FIFO-load range so a stretched read cannot block past the run horizon.
    if(a>=0xc700 && a<0xc800) { cpu_write(a,255); v=255; }
    else v=read(a);
    SR_DIAGNOSTIC(if(bus) bus(elapsed_cycles,false,a,v);)
    return v;
}
void SoundBoard::cpu_write(unsigned a,unsigned v) {
    SR_DIAGNOSTIC(if(bus) bus(elapsed_cycles,true,a,v);)
    if(a>=0xc700 && a<0xc800) {
        const unsigned n=a>=0xc780?0:1;
        if(fifo[n].input_busy()) {
            if(pending) throw std::logic_error("Second sound write while E is stretched");
            pending=Pending{a,v}; stall_start=elapsed_cycles;
            return;
        }
    }
    write(a,v);
}
void SoundBoard::run(std::uint64_t cycles) {
    target+=cycles;
    while(elapsed_cycles<target) {
        if(held) { tick(); ++held_time; }
        else if(pending) {
            // CPU execution is suspended while peripheral and audio time continue.
            // Commit once, only after space opens; never run through a caller's
            // requested horizon inside a blocking full-FIFO write callback.
            SR_DIAGNOSTIC(++stats.stalls;) tick();
            const unsigned n=pending->address>=0xc780?0:1;
            if(!fifo[n].input_busy()) {
                write(pending->address,pending->value); pending.reset();
            } else if(elapsed_cycles-stall_start>=board_clock::sound_e_hz)
                throw std::runtime_error("MAME sound FIFO clock stretch exceeded one second");
        } else {
            update_lines();
            if(auto charged=cpu.resume(1); charged>1)
                throw std::logic_error("CPU exceeded sound-board E-cycle horizon: cycles="+std::to_string(elapsed_cycles)+" PC="+std::to_string(program_counter())+" charge="+std::to_string(charged));
        }
    }
}
std::vector<sr::EffectsSample> SoundBoard::take_audio() {
    auto result = std::move(audio);
    audio.clear();
    return result;
}
} // namespace sr


namespace sr {
void SoundBoard::checkpoint(StateArchive& a) {
    cpu.checkpoint(a);host.checkpoint(a);command.checkpoint(a);status.checkpoint(a);reset_control.checkpoint(a);
    ptm.checkpoint(a);for(auto& f:fifo)f.checkpoint(a);
    a(gain,ram,elapsed_cycles,held,target,held_time,stall_start,phase,area,previous,filtered,dac_signal,signal_dirty,audio);
    bool has=pending.has_value();a(has);
    Pending p{};if(pending)p=*pending; a(p.address,p.value);
    if(a.loading) {if(has)pending=p;else pending.reset();}
    SR_DIAGNOSTIC(a(stats);)
}
}
