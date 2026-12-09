#pragma once
#include "sound_mix.hpp"
#include "build_config.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <vector>
#include "master_scheduler.hpp"
#include "disc_sync.hpp"
#include "overlay_snapshot.hpp"
namespace sr {
class SoundBoard;
// Completed RF background acquisition from the last field. This carries
// no foreground state and never changes ROM-visible timing.
struct RfScannedField {
    std::uint64_t epoch=0;
    int picture=-1;
    unsigned pan=0;
    bool expand=false, valid=false;
};
RfScannedField rf_scanned_field();
std::array<RfScannedField,3> rf_recent_scans();
void connect_sound(SoundBoard *board);
std::vector<sr::EffectsSample> take_sound_audio();

#if SR_DIAGNOSTICS
// Opt-in capture experiment. Empty path selects coherent picture numbers with
// a zero payload, isolating removal of the legacy read-side effects. Call after
// load. The file contains 42 bytes per zero-based video ordinal; the ROM retains
// responsibility for header/checksum rejection and gameplay interpretation.
void diagnostic_disc_data(const std::filesystem::path &packets = {});
struct TimingState {
    std::uint64_t instructions, cycles, refreshes;
    // In cycle mode cycles includes E-clock opportunities stolen by DMA.
    std::uint64_t halt_cycles{}, blits{};
};
TimingState timing_state();

#endif
// Low-level cycle-based board setup. Non-cycle timing modes are unsupported.
void use_field_timing(bool enabled, bool nominal_cycle_budget = false);
#if SR_DIAGNOSTICS
bool field_timing_enabled();
#endif
// Select the MAME backend for nominal board timing before execution. DMA remains
// asynchronous to main CPU execution; legacy-dma-stall is an explicit counterfactual.
void use_mame_main_cpu();
// Normal playback policy: MAME main CPU, concurrent VGG DMA, the center
// capture-constrained counter, and analog-derived disc-sync clock inhibition.
// Select after load, before execution. False is an explicit free-pin control.
void use_disc_sync_timing(bool inhibition = true);

#if SR_DIAGNOSTICS
// Synthetic pin inputs for scheduler validation only; select before execution.
// Empty inputs select the pin model with its request held clear. No sync source
// or active gameplay-inhibition policy is implied by this diagnostic interface.
void diagnostic_clock_inputs(std::vector<ClockInputEvent> events);
void diagnostic_sync_inputs(VggSyncInputs::Wiring wiring, std::function<bool(std::uint64_t)> waveform);
void diagnostic_sync_inputs(VggSyncInputs::Wiring wiring, DiscSyncWaveform waveform);

#endif

#if SR_DIAGNOSTICS
struct MasterTimeState {
    std::uint64_t ticks, e_opportunities, cpu_cycles;
    bool pin_mode, e, inhibit;
    std::uint8_t outputs;
    bool divider6;
};
MasterTimeState master_time_state();

// Counterfactual controls for the MAME diagnostic only. Percentages scale new
// transfers; release_tail adds busy E cycles without changing pixel content.
// Call at a field boundary after an identical startup; never cabinet timing.
void diagnostic_dma_intervention(unsigned padding_percent, unsigned drawing_percent, unsigned release_tail);
void diagnostic_raster_phase(int cycles);
// Bounded counterfactuals: instruction-boundary DMA grant, queued-row readiness,
// or count/reset geometry. Never selects a production timing model.
void diagnostic_shared_model(const char *name);
// Capture-derived counter bounds for nominal MAME diagnostics only.
void diagnostic_capture_counter(unsigned variant);

#endif
struct Input {
    bool left{}, right{}, up{}, down{}, turbo{}, start1{}, start2{}, coin{}, test{}, advance{},
        reset{};
    // Optional absolute encoder positions. -1 retains the existing keyboard
    // ramps; direct host axes must be quantized before reaching the board.
    int steering_position=-1; // 0..63; center 32
    int throttle_position=-1; // 0..15; released 0
    int brake_position=-1; // 0..3; -1 retains digital full brake via down
};
struct VideoRequest {
    int frame;
    int step;
    int displacement;
    bool expanded;
    bool redraw;
    // A completed absolute seek changes the selected frame without a relative step.
    bool seek{};
    bool transport_enabled{};
};

#if SR_DIAGNOSTICS
struct DiagnosticState {
    int a, b, x, y, u, s, dp, flags;
    std::uint64_t ram_hash, vram_hash, nvram_hash;
};
DiagnosticState diagnostic_state();
unsigned diagnostic_rom_bank();
void observe_disc_commands(std::function<void(int, int)> observer);
// Legacy bus events use instruction-boundary timestamps; the MAME diagnostic
// backend timestamps its CPU bus events at charged E cycles.
void observe_timing(std::function<void(const char *, int, int, int, int)> observer, bool all_ram = false);
// Side-effect-free, ordered diagnostic snapshots of the MAME main-board path.
// cycle counts E opportunities, not elapsed time. Use master_time_state() for
// physical ticks and actual CPU cycles; sequence orders operations at the same time.
// Async DMA release follows peripheral time advancement and precedes the CPU
// bus access. The historical stalled-DMA diagnostic retains its own ordering.
struct BoardTrace {
    const char *event;
    std::uint64_t cycle, sequence, dma_remaining, dma_id;
    unsigned pc, cpu_pc, cc, s, x, y, u, d, dp, boundary;
    unsigned line, count, field, end_screen, main_a, main_b, vgg_a, vgg_b;
    unsigned main_irqa, main_irqb, vgg_irqa, vgg_irqb, irq_input, firq_input;
    unsigned software_field, field_error, irq_marker, digit, task, task_cursor;
    unsigned wait, continuation, bank, control, width, height, source, destination;
    unsigned queue_row, queue_height, queue_flags;
    int address, value;
    std::uint64_t master_ticks;
};
void observe_board(std::function<void(const BoardTrace &)> observer);
void observe_execution(std::function<void(int, unsigned, bool)> observer);
void trace_blits(const std::filesystem::path &output);

#endif
void load(const std::filesystem::path &assets,const std::filesystem::path &nvram_file = {});
// Legacy player only: load the hash-bound .biphase sidecar after selecting disc timing.
// The raster publishes decoded bytes; the original ROM processes the packets.
void load_disc_data(const std::filesystem::path &video,const std::filesystem::path &sidecar = {});
class VerifiedDiscData;
// Attach owned, already validated bytes to a freshly reset ordinary-timing board.
void load_disc_data(const VerifiedDiscData& data);
namespace media { struct RfBundle; }
// Experimental RF path. Each field comes from the board's own transport state.
void load_rf_disc_data(const media::RfBundle& bundle);
using RfTrace = std::function<void(char, std::uint64_t, int, unsigned, unsigned)>;
void observe_rf_disc(RfTrace observer);
#if SR_DIAGNOSTICS
void diagnostic_disc_publication(int master_ticks,int ordinal_offset=0,bool swap_parities=false);
#endif
VideoRequest tick(const Input &input);
// Latched ROM startup milestone; read only on the board owner, like capture_overlay.
bool startup_ready();
unsigned startup_persistent_accesses();
// Same-build field-boundary checkpoint, excluding NVRAM. Capture/restore only on the board owner.
std::vector<unsigned char> startup_checkpoint();
void restore_startup_checkpoint(const std::vector<unsigned char>& bytes);
std::array<std::uint8_t,32> startup_identity();
// Call on the owner of the emulation state, after tick and before the next tick.
OverlaySnapshot capture_overlay();
void composite(std::vector<std::uint32_t> &screen, const std::vector<std::uint32_t> &video);
void save(const std::filesystem::path &file);
int frame_number();
int program_counter();
int read_memory(int address);
void write_memory(int address, int value);
#if SR_DIAGNOSTICS

#endif
} // namespace sr

