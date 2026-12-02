#pragma once
#include "sound_mix.hpp"
#include "build_config.hpp"
#include "mame6809.hpp"
#include <optional>
#include "sound_devices.hpp"
#include <filesystem>
#include <fstream>
#include <vector>

namespace sr {
class SoundBoard {
  public:

#if SR_DIAGNOSTICS
    struct Stats {
        std::uint64_t cycles = 0, instructions = 0, loads[2]{}, transitions[2]{}, stalls = 0, commands = 0;
    } stats;

#endif
    mame::Cpu cpu;
    SR_DIAGNOSTIC(std::function<void(std::uint64_t,bool,unsigned,unsigned)> bus;)
    Pia6821 host, command, status, reset_control;
    Ptm6840 ptm;
    std::array<Fifo2812, 2> fifo;
    std::array<unsigned, 4> gain{};
    std::array<unsigned char, 2048> ram{};
    std::array<unsigned char, 8192> rom{};

#if SR_DIAGNOSTICS
    std::ofstream trace;
    std::ofstream host_trace;

#endif
    explicit SoundBoard(const std::filesystem::path &assets);
    SoundBoard(const SoundBoard &) = delete;
    SoundBoard &operator=(const SoundBoard &) = delete;
    SoundBoard(SoundBoard &&) = delete;
    SoundBoard &operator=(SoundBoard &&) = delete;
    void reset_line(bool asserted);

#if SR_DIAGNOSTICS
    void diagnostic() {
        cpu.set_line(mame::Cpu::Line::Nmi, true);
        cpu.set_line(mame::Cpu::Line::Nmi, false);
    }
#endif

    void checkpoint(StateArchive& archive);
    void run(std::uint64_t cycles);
    // Immediate device access for probes/setup. CPU callbacks additionally defer
    // busy FIFO strobes without advancing beyond the caller's run horizon.
    unsigned read(unsigned address);
    void write(unsigned address, unsigned value);
    void host_write(unsigned reg, unsigned value) {
        SR_DIAGNOSTIC(if (host_trace)
            host_trace << stats.cycles << ',' << reg << ',' << value << '\n';)
        host.write(reg, value);
    }
    unsigned host_read(unsigned reg, unsigned dips) {
        host.set_input(0, dips);
        return host.read(reg);
    }
    // Samples contain already attenuated DAC contributions in FL/FR/BL/BR order, before
    // the disc mix. Taking a block never rewinds the sound board clock.
    std::vector<sr::EffectsSample> take_audio();
    static float attenuation(unsigned code);
    bool pending_write() const { return pending.has_value(); }
    std::uint64_t held_cycles() const { return held_time; }
    std::uint64_t cycles() const { return elapsed_cycles; }
    int program_counter() const { return cpu.registers().pc; }

  private:
    std::uint64_t elapsed_cycles = 0;
    struct Pending { unsigned address, value; };
    std::optional<Pending> pending;
    bool held = false;
    bool fast_timer = false;
    std::uint64_t target = 0, held_time = 0, stall_start = 0;
    void update_lines();
    unsigned cpu_read(unsigned address);
    void cpu_write(unsigned address, unsigned value);
    unsigned phase = 0;
    std::array<double, 4> area{}, previous{}, filtered{};
    std::array<double, 4> dac_signal{};
    bool signal_dirty = true;
    std::vector<sr::EffectsSample> audio;
    void tick();
    void update_status();
};
} // namespace sr

