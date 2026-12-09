#include "core.hpp"
#include "cabinet_controls.hpp"
#include "board_clock.hpp"
#include "sound_board.hpp"
#include "peripheral_timing.hpp"
#include "mame6809.hpp"
#include "disc_sync.hpp"
#include "disc_data.hpp"
#include "disc_audio.hpp"
#include "rf_manchester_ram.hpp"
#include <cstdlib>
#include "sha256.hpp"
#include <memory>
#include <optional>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <string>
#include <source_location>
namespace sr {
namespace {
// Keep measured and provisional timings explicit. The receiver's schedule
// uses 100 ps units: three ticks of the 24 MHz oscillator equal 1250 units.
// The two directions below round in opposite directions on purpose.
constexpr unsigned master_ticks_per_receiver_group = 3;
constexpr unsigned receiver_units_per_group = 1250;
constexpr int receiver_window_on_count = 241, receiver_window_off_count = 254;
constexpr int receiver_extra_window_count_a = 11;

constexpr int expander_pan_latch_count = 0;
constexpr int receiver_source_handoff_count = 10;

constexpr int long_search_threshold_pictures = 1024;
constexpr unsigned short_search_fields = 79, long_search_fields = 120;
constexpr unsigned short_verify_fields = 51, long_verify_fields = 39;

constexpr unsigned field_phase_units_per_master_tick = 2500;

// Video Graphics Generator (VGG) work, the laserdisc interface, and the
// independent sound board are wired together here. CPU execution is supplied
// exclusively by the licensed MAME backend.
std::array<int, 0x20001> ram{};
std::array<int, 0xc001> vram{};
detail::OverlayScanout overlay_scanout;
std::array<int, 0x401> nvram{};
int brom[65][0x4001]{};
std::array<int, 1024> prom{};
std::array<int, 16> blitter_reg{};
std::array<std::uint32_t, 1024> colors{};
int bancoroms = 0, colormask = 0, paleta = 0, expander = 1;
int cuadro = 0, play = 0, capture = 0, tempframe = 0, vertical = 255;
bool seek_pending = false, synthetic_seek_step = false;
int dips = 0, control1 = 255, control2 = 255;
int cc = 0, dd = 0;
int displacement = -380, refresh = 0;
float steer = 32, accel = 0;
int irq_remaining = 17833, pause_remaining = 134;
bool auto_key = false;

#if SR_DIAGNOSTICS
bool captured_disc_data = false;
std::vector<unsigned char> disc_packets;
std::function<void(int, int)> disc_observer;
std::function<void(const char *, int, int, int, int)> timing_observer;
bool observe_all_ram = false;
std::function<void(int, unsigned, bool)> execution_observer;
std::ofstream blit_trace;

#endif
SoundBoard *sound = nullptr;
std::uint64_t sound_phase = 0;
std::uint64_t pending_sound_instructions = 0;
std::uint64_t total_refreshes = 0;
std::uint64_t startup_message_field = 0;
unsigned startup_nvram_accesses=0;
SR_DIAGNOSTIC(std::uint64_t total_gates = 0;)
bool field_timing = false;
bool field_cycle_budget = false;
bool field_irq_raised = false;
RasterClock raster;
DiscData disc_data;
MasterScheduler master_scheduler;
std::optional<media::RfBundle> rf_disc;
media::RfManchesterRam rf_ram;
bool rf_have_field = false;
struct RfRelocation { int target=0; std::uint64_t completed_field=0; };
RfRelocation rf_relocation;
bool rf_publish_at_v10 = false;
bool rf_defer_search_ack = false;
bool rf_pair_steps = false;
bool rf_skip_redundant_receiver = false;
std::uint64_t rf_ack_field = 0;
int rf_previous_vertical = -1;
int rf_previous_control = -1;
RfTrace rf_observer;

media::RfManchesterRam::Tick rf_time() {
    // 24 MHz master cycles converted to 100 ps units.
    const auto t = master_scheduler.ticks();
    return media::RfManchesterRam::Tick((t/master_ticks_per_receiver_group)*receiver_units_per_group
        + (t%master_ticks_per_receiver_group)*receiver_units_per_group/master_ticks_per_receiver_group);
}
void rf_advance() {
    rf_ram.advance(rf_time(), [](auto at, unsigned a, unsigned b, unsigned) {
        if (rf_observer) rf_observer('W', at, int(a), b, 0);
        (void)at; (void)a; (void)b;
    });
}
unsigned rf_service() {
    const auto due=rf_ram.next_write();
    if (due<0) return ~0u;
    const auto units=std::uint64_t(due);
    // Round up so the scheduler never services a write before it is due.
    const auto master=units/receiver_units_per_group*master_ticks_per_receiver_group
        + (units%receiver_units_per_group*master_ticks_per_receiver_group
            + receiver_units_per_group-1)/receiver_units_per_group;
    return unsigned(master>master_scheduler.ticks()?master-master_scheduler.ticks():1);
}
void rf_new_field() {
    rf_advance();
    if (rf_relocation.completed_field) return;
    const auto parity=unsigned(raster.fields()&1);
    const auto relative=std::int64_t(cuadro) - rf_disc->first_picture;
    if (rf_observer) rf_observer('F', rf_time(), cuadro, parity, relative>=0 && std::uint64_t(relative)<rf_disc->video_index.size());
    if (relative>=0 && std::uint64_t(relative)<rf_disc->video_index.size())
        rf_ram.begin_field(rf_disc->fields[2*std::size_t(relative)+parity], rf_time());
    else
        rf_ram.cut(rf_time());
    rf_have_field=true;
}
std::filesystem::path loaded_assets;
std::array<unsigned char,96> loaded_disc_identity{};
bool mame_cycle_pending=false, pending_irq=false, pending_firq=false;
std::uint64_t pending_sound_ticks=0, sound_tick_remainder=0;
void advance_mame_time(unsigned ticks, bool e_edge);
std::unique_ptr<mame::Cpu> main_mame;
bool mame_field_reset = false;

#if SR_DIAGNOSTICS
std::function<void(const BoardTrace &)> board_observer;
std::uint64_t board_sequence = 0;
bool mame_irq_input = false, mame_firq_input = false;
std::array<unsigned, 9> last_board_signals{};
bool board_signals_valid = false;
bool trace_rti = false;
int board_raster_pc=-1, board_raster_address=-1, board_raster_value=-1;
void board_event(const char *, int = -1, int = -1);
void board_signals();

#endif
void set_main_lines(bool irq, bool firq) {
    SR_DIAGNOSTIC(mame_irq_input = irq; mame_firq_input = firq;)
    main_mame->set_line(mame::Cpu::Line::Irq,irq);
    main_mame->set_line(mame::Cpu::Line::Firq,firq);
}
Pia6821 vgg_pia;
bool trace_rf_pan = false;
bool collect_rf_display = false;
unsigned rf_display_pan_at_v0 = 0;
std::array<RfScannedField,3> rf_scans;
unsigned rf_output_pan() {
    return (vgg_pia.pins(0) & 255) | (unsigned(vgg_pia.c2_pin(0)) << 8);
}

void rf_pan_event(char event, unsigned owner) {
    if (!trace_rf_pan || !rf_observer) return;
    // Match the MAME decoder's PA[7:1], CA2 high address and PA0 fine bit.
    // The two video enables remain independent of this nine-bit coordinate.
    const unsigned word = rf_output_pan();
    const unsigned raster_state = unsigned(vertical) | (unsigned(raster.fields() & 1) << 8)
        | (unsigned(ram[0xcbd0] & 3) << 9);
    rf_observer(event, rf_time(), int(owner), word, raster_state);
}
std::uint64_t dma_remaining = 0;
SR_DIAGNOSTIC(std::uint64_t dma_cycles = 0, dma_count = 0;)

// SC2 control register. Column mode changes only address traversal; the
// other bits select how each pair of source nibbles is written.
constexpr unsigned blit_source_columns = 0x01, blit_dest_columns = 0x02;
constexpr unsigned blit_transparent = 0x08, blit_solid = 0x10, blit_shift = 0x20;
constexpr unsigned blit_no_odd = 0x40, blit_no_even = 0x80;
constexpr unsigned blit_no_pixels = blit_no_odd | blit_no_even;
constexpr bool blit_requires_source(unsigned flags) {
    // Transparent solid fills still test source nibbles to find their mask.
    return (flags&blit_transparent) || (!(flags&blit_solid) && (flags&blit_no_pixels)!=blit_no_pixels);
}

#if SR_DIAGNOSTICS
std::uint64_t diagnostic_dma_source_hash=0;
std::uint64_t dma_source_hash() {
    std::uint64_t hash=14695981039346656037ull;
    auto source_row=unsigned((blitter_reg[10]<<8)|blitter_reg[11]);
    const unsigned width=std::max(1,blitter_reg[14]),height=std::max(1,blitter_reg[15]);
    const bool columns=blitter_reg[8]&blit_source_columns,framebuffer=(ram[0xcbc0]&31)==31;
    const bool needs_source=blit_requires_source(blitter_reg[8]);
    bool reported_stale=false;
    for(unsigned y=0;y<height;++y) {
        auto source=source_row;
        for(unsigned x=0;x<width;++x) {
            if(needs_source && framebuffer && source>=vram.size()) throw std::runtime_error("DMA framebuffer source out of range");
            if(needs_source && !framebuffer && source<0x8000 && !reported_stale) {
                const auto expected=brom[(source<0x4000?9:19)+(ram[0xcbc0]&15)][source&0x3fff];
                if(expected!=ram[source+0x10000]) {
                    SR_DIAGNOSTIC(if(timing_observer) timing_observer("graphics_stale_source",0,source,ram[source+0x10000],expected);)
                    reported_stale=true;
                }
            }
            hash^=!needs_source?0:framebuffer?vram[source]:ram[source+0x10000];hash*=1099511628211ull;
            source=(source+(columns?256:1))&65535;
        }
        source_row=columns?(source_row&0xff00)|((source_row+1)&255):(source_row+width)&65535;
    }
    hash^=ram[0xcbc0];hash*=1099511628211ull;hash^=colormask;
    return hash;
}
unsigned diagnostic_padding_percent=100, diagnostic_drawing_percent=100, diagnostic_release_tail=0;
bool diagnostic_boundary_grant=false, diagnostic_row_ready=false;

#endif
bool dma_granted=true;
bool dma_async=false;
void advance_dma(bool);
bool main_instruction_active = false;
int hardware_field = 0;
std::uint64_t field_phase = 0, field_cycles = 0;
SR_DIAGNOSTIC(std::uint64_t field_instructions = 0;)
std::uint64_t field_audio_samples = 0;
std::vector<sr::EffectsSample> field_audio_reservoir;
// The fallback field accumulator advances by 2500 units per master tick.
// Use the rational NTSC duration; pin mode ends fields on the board edge
// instead and does not infer the edge from this accumulator.
constexpr std::uint64_t field_period_units = std::uint64_t(board_clock::microseconds_per_second) * ntsc_rate_denominator;
std::vector<sr::EffectsSample> sound_audio;
void sync_sound() {
    if (!sound || !pending_sound_ticks) return;
    const auto elapsed = sound_tick_remainder + pending_sound_ticks;
    pending_sound_ticks = 0;
    sound_tick_remainder = elapsed % MasterScheduler::ticks_per_sound_cycle;
    sound->run(elapsed / MasterScheduler::ticks_per_sound_cycle);
}
VideoRequest presentation();
int peekb(int);
void pokeb(int, int);
void blitter(int);
bool blitter_reads_vram() {return (ram[0xcbc0]&31)==31;}
int pc=0, irq_act=0, firq_act=0;
#include "williams_dma.inc"
// Control-register peeks suppress MAME side effects; all ROM task data below
// comes directly from backing RAM. Never use the production I/O read path here.

#if SR_DIAGNOSTICS
void board_event(const char *event, int address, int value) {
    SR_DIAGNOSTIC(if(!board_observer || !main_mame) return;)
    const auto r=main_mame->registers();
    const auto word=[](unsigned a) { return (ram[a&65535]<<8)|ram[(a+1)&65535]; };
    board_observer({event,field_cycles,board_sequence++,dma_remaining,dma_count,
        unsigned(pc),r.pc,r.cc,r.s,r.x,r.y,r.u,unsigned(r.a)*256+r.b,r.dp,main_mame->at_boundary(),
        raster.line(),raster.count(),unsigned(hardware_field),raster.end_screen(),
        sound?sound->host.peek(1):0,sound?sound->host.peek(3):0,vgg_pia.peek(1),vgg_pia.peek(3),
        sound?sound->host.irq(0):false,sound?sound->host.irq(1):false,vgg_pia.irq(0),vgg_pia.irq(1),
        mame_irq_input,mame_firq_input,unsigned(ram[0xa101]),unsigned(ram[0xa100]),unsigned(ram[0xa114]),
        unsigned(ram[0xaf00]),unsigned(word(0xa6cb)),unsigned(word(0xa6cd)),
        unsigned(word(r.y+4)),unsigned(word(r.y+6)),unsigned(bancoroms),
        unsigned(blitter_reg[8]),unsigned(blitter_reg[14]),unsigned(blitter_reg[15]),
        unsigned((blitter_reg[10]<<8)|blitter_reg[11]),unsigned((blitter_reg[12]<<8)|blitter_reg[13]),
        unsigned(ram[(r.x+5)&65535]),unsigned(ram[(r.x+7)&65535]),unsigned(ram[(r.x+8)&65535]),address,value,master_scheduler.ticks()});
}
#endif

#if SR_DIAGNOSTICS
void board_signals() {
    SR_DIAGNOSTIC(if(!board_observer || !main_mame) return;)
    const std::array<unsigned,9> now={unsigned(main_mame->registers().cc&0x50),
        sound?sound->host.peek(1):0,sound?sound->host.peek(3):0,vgg_pia.peek(1),vgg_pia.peek(3),
        unsigned(mame_irq_input),unsigned(mame_firq_input),
        sound?unsigned(sound->host.irq(0)||sound->host.irq(1)):0,unsigned(vgg_pia.irq(0))};
    if(!board_signals_valid || now!=last_board_signals) {
        last_board_signals=now; board_signals_valid=true; board_event("signals");
    }
}
#endif



void bank(int slot, int destination) {
    if (slot < 0 || slot >= 65 || destination < 0 ||
        std::size_t(destination) + 0x4000 > ram.size())
        throw std::out_of_range("Board ROM mapping");
    std::copy_n(brom[slot], 0x4000, ram.begin() + destination);
}
void command(int value) {
    if (rf_observer) rf_observer('C', rf_time(), value, unsigned(pc), ram[0xa136]);
    SR_DIAGNOSTIC(if (disc_observer) disc_observer(pc, value);)
    // Seek commands carry an unsigned big-endian picture number. Other
    // transport commands are a signed relative step for the next field.
    if (capture != 0) {
        tempframe = (tempframe << 8) | (value & 255);
        if (++capture == 3) {
            capture = 0;
            if (rf_disc) {
                // These two wait times reproduce the observed absolute
                // searches. The picture threshold just chooses between the
                // two cases; it is not a calibrated model of the pickup.
                const auto fields = std::abs(tempframe-cuadro) > long_search_threshold_pictures
                    ? long_search_fields : short_search_fields;
                rf_advance();
                rf_ram.cut(rf_time());
                rf_relocation = {tempframe,raster.fields()+fields};
                if (rf_defer_search_ack) {
                    // The player interface (PIF) can acknowledge after the
                    // picture is available. The remaining waits come from
                    // reference traces, not from a simulation of the servo.
                    const auto verification_fields = fields==short_search_fields
                        ? short_verify_fields : long_verify_fields;
                    rf_ack_field = rf_relocation.completed_field + verification_fields;
                }
                if (rf_observer) rf_observer('H', rf_time(), tempframe, fields, raster.fields()&1);
            } else {
                cuadro = tempframe;
                play = 1;
                seek_pending = synthetic_seek_step = true;
            }
        }
        ram[0xcb82] = value;
        return;
    }
    if (value == 3 || value == 0x13) {capture = 1; tempframe = 0; return;}
    static constexpr std::array<int,6> increments{1,2,3,4,-1,-2};
    if (value >= 0x0d && value <= 0x12) {
        play = increments[unsigned(value - 0x0d)];
        synthetic_seek_step = false;
    }
    ram[0xcb82] = value;
}
bool rf_verifier_register(unsigned a);
// Hardware reads and writes go through these decoders. The RAM image also
// holds copies of switched program/graphics ROM banks, so a hot fetch need
// not resolve the same bank over and over.
void pokeb(int address, int data) {
    const unsigned a = unsigned(address) & 0xffff;
    const unsigned value = unsigned(data) & 255;
    if (rf_observer && ((a>=0xa130 && a<=0xa137) || a==0xd016 || a==0xd017))
        rf_observer('Y',rf_time(),int(a),value,unsigned(pc));
    if (rf_observer && rf_verifier_register(a) && master_scheduler.ticks()>=3235200000ull &&
        master_scheduler.ticks()<3372000000ull)
        rf_observer('Z',rf_time(),int(a),value,unsigned(pc));
    const bool graphics = a < 0xa000 || (a >= 0xcbb0 && a < 0xcbd0);
    if (dma_async && dma_remaining && graphics) {
        SR_DIAGNOSTIC(if(timing_observer) timing_observer("graphics_write_dropped",pc,a,value,vertical);)
        SR_DIAGNOSTIC(if(board_observer) board_event("dma_bus_write_dropped",a,value);)
        return;
    }
    SR_DIAGNOSTIC(if(timing_observer && a>=0xcbc0 && a<=0xcbcf) timing_observer("graphics_write",pc,a,value,vertical);)
    SR_DIAGNOSTIC(if(timing_observer && ((a>=0xa100 && a<=0xa13f) || a==0xcb82 ||
        (observe_all_ram && ((a>=0xa000 && a<0xc000) || (a>=0xd000 && a<0xd800)))))
        timing_observer("write",pc,a,value,vertical);)
    // The address decoder selects one target. Device writes do not fall through
    // to the RAM image used for debugger observations.
    if ((a & 0xfff0) == 0xcb80) {
        vgg_pia.write(a & 3, value);
        if ((a & 3) < 2) rf_pan_event('J', a);
        if ((a & 3)==2 && (vgg_pia.peek(3)&4)) command(value);
        return;
    }
    if ((a & 0xfff8)==0xc980 && sound) {
        sync_sound();
        if (a & 4) sound->reset_control.write(a & 3,value);
        else sound->host_write(a & 3,value);
    }
    switch (a >> 12) {
    case 0: case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 8: case 9:
        vram[a]=value; return;
    case 10: case 11: ram[a]=value; return;
    case 13: if (a<0xd800) ram[a]=value; return;
    case 14: case 15: return;
    default: break;
    }
    if (a>=0xcc00) {
        if (!startup_ready()) ++startup_nvram_accesses;
        nvram[a & 0x3ff]=value; return;
    }
    if (a<0xc800) {
        ram[a]=value;
        const unsigned index=(a-0xc000)/2;
        if(index<160) {
            const unsigned low=ram[0xc000+2*index],high=ram[0xc001+2*index],gain=high>>4;
            const auto channel=[gain](unsigned nibble){return ((nibble*gain)>>4)<<4;};
            colors[index]=0xff000000u | (channel(low&15)<<16) | (channel(low>>4)<<8) | channel(high&15);
        }
        return;
    }
    if (a>=0xc900 && a<0xc97f) {ram[a]=0x15;return;}
    if (a==0xc800) {
        bancoroms=value&15;
        switch(bancoroms) {
        case 0: bank(3,0);bank(5,0x4000);break;
        case 4: bank(4,0);break;
        default:break;
        }
    }
    if (a==0xcbc0) {
        const unsigned page=value&15;
        bank(9+page,0x10000);bank(19+page,0x14000);
        if(bancoroms==1) {bank(9+page,0);bank(19+page,0x4000);}
    }
    if(a==0xcbc1)colormask=value&63;
    if(a>=0xcbb0 && a<=0xcbbf) {
        blitter_reg[a&15]=value;
        if(a==0xcbb8) {
            SR_DIAGNOSTIC(if(blit_trace.is_open()) {
                blit_trace<<pc<<','<<cuadro<<','<<blitter_reg[8]<<','<<blitter_reg[9]<<','
                    <<((blitter_reg[10]<<8)|blitter_reg[11])<<','<<((blitter_reg[12]<<8)|blitter_reg[13])<<','
                    <<blitter_reg[14]<<','<<blitter_reg[15]<<','<<colormask<<','<<ram[0xcbc0]<<'\n';
            })
            // The command starts a transfer. Later, advance_dma commits it
            // and toggles CA1 on the VGG's peripheral interface adapter.
            dma_remaining=blitter_halt_cycles(value,blitter_reg[14],blitter_reg[15]);
            SR_DIAGNOSTIC(if(blit_trace.is_open()) diagnostic_dma_source_hash=dma_source_hash();)
            SR_DIAGNOSTIC(const bool padding=pc>=0xeaf7 && pc<=0xeb10 && value==0xc0 && blitter_reg[15]==65;
                const unsigned percent=padding?diagnostic_padding_percent:diagnostic_drawing_percent;
                dma_remaining=std::max<std::uint64_t>(1,(dma_remaining*percent+99)/100)+diagnostic_release_tail;)
            dma_granted=true;SR_DIAGNOSTIC(dma_granted=!diagnostic_boundary_grant;++dma_count;)
            vgg_pia.c1(0,false);
            SR_DIAGNOSTIC(if(timing_observer) timing_observer("dma_start",pc,a,int(dma_remaining),vertical);)
        }
    }
    if(a==0xcba0)return;
    if(a==0xcbd0)expander=(value>>1)&1;
    if(a>=0xcbe0 && a<=0xcbef)paleta=value&63;
    ram[a]=value;
    if (a==0xcbd0) rf_pan_event('J', a);
}
bool rf_verifier_register(unsigned a) {
    return a==0xa100 || a==0xa101 || a==0xa112 ||
           (a>=0xa12d && a<=0xa12f) || (a>=0xa1bd && a<=0xa1be);
}
int peekb(int address) {
    const unsigned a=unsigned(address)&65535;
    unsigned result=0;
    if(a<0xa000 && bancoroms==2)result=vram[a];
    else if(a>=0xcc00 && a<0xd000)result=nvram[a&1023];
    else if(a>=0xd800 && a<0xe000)result=255;
    else if((a&0xfff0)==0xcb80) {
        if ((a&3)==3)
            result=(rf_ack_field && raster.fields()<rf_ack_field) ? 0 : 128;
        else
            result=vgg_pia.read(a&3);
    }
    else if((a&0xfffc)==0xc980 && sound) {sync_sound();result=sound->host_read(a&3,dips);}
    else if(a>=0xc900 && a<0xc97f)result=0x15;
    else if(a==0xc980)result=dips;
    else if(a==0xc983)result=128;
    else if(a==0xc984)result=control1;
    else if(a==0xc986)result=control2;
    else if(a==0xcb90)result=hardware_field;
    else if(a==0xcba0)result=vertical;
    else if(a>=0xcb00 && a<0xcb80) {
        if (rf_disc) {
            rf_advance();
            result=rf_ram.read(rf_time(), a&127, 0xff);
            if (rf_observer) rf_observer('R', rf_time(), a&127, unsigned(result), unsigned(vertical));
        } else if(disc_data.loaded())result=disc_data.read(a&127);
        else {
            // A no-payload diagnostic exposes a coherent BCD picture number.
            const unsigned picture=unsigned(std::clamp(cuadro,0,79999));
            auto bcd=[](unsigned n){return ((n/10)<<4)|(n%10);};
            if(a==0xcb00)result=0xf8|(picture/10000);
            else if(a==0xcb01)result=bcd((picture/100)%100);
            else if(a==0xcb02)result=bcd(picture%100);
            SR_DIAGNOSTIC(else if(captured_disc_data && cuadro>=0) {
                const auto index=std::size_t(cuadro)*42+(a-0xcb03)%42;
                if(index<disc_packets.size())result=disc_packets[index];
            })
        }
    } else result=ram[a];
    SR_DIAGNOSTIC(if(timing_observer && (a==0xcb90 || a==0xcba0 || a==0xcb81 || a==0xcb83 ||
        (observe_all_ram && ((a>=0xa100 && a<=0xa19f) || (a>=0xcb00 && a<=0xcb56)))))
        timing_observer("read",pc,a,result&255,vertical);)
    if (rf_observer && (rf_verifier_register(a) ||
        ((a==0xcb90 || a==0xcba0 || (a>=0xcb00 && a<=0xcb02)) &&
         (pc>=0xe472 && pc<=0xe4d6))) &&
        master_scheduler.ticks()>=3235200000ull && master_scheduler.ticks()<3372000000ull)
        rf_observer('Q',rf_time(),int(a),result&255,unsigned(pc));
    return result&255;
}
std::vector<unsigned char> bytes(const std::filesystem::path &p) {
    std::ifstream f(p, std::ios::binary);
    if (!f)
        throw std::runtime_error("Cannot open " + p.string());
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}
void input(const Input &controls) {
    if(controls.steering_position < -1 || controls.steering_position > cabinet::steering_max ||
       controls.throttle_position < -1 || controls.throttle_position > cabinet::throttle_max)
        throw std::invalid_argument("Cabinet encoder position outside its opto range");
    const unsigned momentary=(unsigned(controls.advance)<<1)|(unsigned(controls.reset)<<2)|(unsigned(controls.coin)<<3);
    if(controls.test && !auto_key)dips^=1;
    dips=(dips&~14)|momentary;auto_key=controls.test;
    if(controls.steering_position>=0)steer=float(controls.steering_position);
    else {
        const float direction=float(controls.right)-float(controls.left);
        const float centering=controls.left||controls.right?0.f:steer<32?.5f:steer>32?-.5f:0.f;
        steer=std::clamp(steer+direction*.5f+centering,0.f,63.f);
    }
    control1=int(cabinet::steering_bits(unsigned(std::nearbyint(steer)))) |
        (controls.start1?0:64)|(controls.start2?0:128);
    accel=controls.throttle_position>=0?float(controls.throttle_position):
        std::clamp(accel+(controls.up?.5f:-.5f),0.f,16.f);
    unsigned brake=controls.brake_position>=0?cabinet::brake_bits(unsigned(controls.brake_position)):0x30;
    if(controls.down)brake=0;
    control2=cabinet::throttle_bits(unsigned(std::nearbyint(accel)))|brake|(controls.turbo?0:64)|128;
}
// Translate the transport latch into a request. The host may decode it
// early, but only these emulated boundaries make it visible to the ROM.
VideoRequest presentation() {
    VideoRequest result{cuadro,play,displacement,expander==0,refresh!=0};
    if(!refresh)return result;
    if (rf_relocation.completed_field && raster.fields() >= rf_relocation.completed_field) {
        cuadro = rf_relocation.target;
        rf_relocation = {};
        play = 1;
        seek_pending = synthetic_seek_step = true;
        if (rf_observer) rf_observer('U', rf_time(), cuadro, raster.fields()&1, 0);
    }
    const bool moving=!rf_relocation.completed_field && ram[0xa136]>0;
    result.seek=seek_pending;result.transport_enabled=moving;
    // Short moves choose the next complete picture. A command accepted late
    // stays pending until A; the next command can still replace it. An
    // absolute SEARCH completion retains its own acquisition phase.
    const bool consume=moving &&
        (!rf_pair_steps || !rf_disc || synthetic_seek_step || !(raster.fields() & 1));
    result.step=consume && !synthetic_seek_step?play:0;
    if(consume) {
        SR_DIAGNOSTIC(if(timing_observer) timing_observer("consume",pc,0xa136,play,vertical);)
        cuadro+=synthetic_seek_step?0:play;
        play=0;synthetic_seek_step=false;
    }
    cuadro=std::max(0,cuadro);
    displacement=expander?-50:-1073+2*((ram[0xd004]<<8)|ram[0xd005]);
    result.frame=cuadro;result.displacement=displacement;
    seek_pending=false;refresh=0;
    return result;
}

} // namespace
RfScannedField rf_scanned_field() { return rf_scans.back(); }
std::array<RfScannedField,3> rf_recent_scans() { return rf_scans; }
void connect_sound(SoundBoard *board) {
    sync_sound();
    sound = board;
    pending_sound_instructions = pending_sound_ticks = sound_tick_remainder = 0;
    if (board)
        board->reset_line(true); // Host CA2 is pulled high until main-ROM initialization.
    // Round the cumulative peripheral clock upward by less than one E cycle,
    // so a sample exactly on a refresh boundary belongs to that audio block.
    sound_phase = board ? (field_timing ? 60000ull : 30000ull) * 256 * 135 * 1000 - 1 : 0;
    sound_audio.clear();
}
std::vector<sr::EffectsSample> take_sound_audio() {
    auto result = std::move(sound_audio);
    sound_audio.clear();
    return result;
}
void load(const std::filesystem::path &assets,const std::filesystem::path &nvram_file) {
    SR_DIAGNOSTIC(captured_disc_data = false; disc_packets.clear();)
    connect_sound(nullptr);
    main_mame.reset();
    SR_DIAGNOSTIC(board_observer = {}; board_sequence=0; board_signals_valid=false; trace_rti=false;)
    SR_DIAGNOSTIC(mame_irq_input=mame_firq_input=false;)
    total_refreshes = 0; SR_DIAGNOSTIC(total_gates = 0;)
    field_timing = false;
    field_cycle_budget = false;
    field_irq_raised = false;
    raster.reset();
    overlay_scanout.reset();
    disc_data.clear();
    rf_disc.reset(); rf_ram={}; rf_have_field=false; rf_observer={}; rf_relocation={}; rf_ack_field=0;
    rf_scans={};rf_display_pan_at_v0=0;
    master_scheduler.reset(); mame_cycle_pending=false;
    loaded_assets=assets;loaded_disc_identity={};
    vgg_pia.reset();
    SR_DIAGNOSTIC(diagnostic_padding_percent=diagnostic_drawing_percent=100; diagnostic_release_tail=0;)
    SR_DIAGNOSTIC(diagnostic_boundary_grant=diagnostic_row_ready=false;) dma_async=false; dma_granted=true;
    dma_remaining = 0; SR_DIAGNOSTIC(dma_cycles = dma_count = 0;)
    main_instruction_active = false;
    hardware_field = 0;
    field_phase = field_cycles = field_audio_samples = 0; SR_DIAGNOSTIC(field_instructions = 0;)
    field_audio_reservoir.clear();
    startup_message_field = 0;startup_nvram_accesses=0;

#if SR_DIAGNOSTICS
    blit_trace.close();
    blit_trace.clear();
    disc_observer = {};
    timing_observer = {};
    observe_all_ram = false;
    execution_observer = {};

#endif
    ram.fill(0);
    vram.fill(0);
    nvram.fill(0);
    colors.fill(0);
    blitter_reg.fill(0);
    for (auto &b : brom)
        std::fill(std::begin(b), std::end(b), 0);
    bancoroms = colormask = paleta = 0;
    expander = 1;
    cuadro = play = capture = tempframe = 0;
    seek_pending = synthetic_seek_step = false;
    vertical = 255;
    dips = 0;
    control1 = control2 = 255;
    displacement = -380;
    refresh = 0;
    steer = 32;
    accel = 0;
    irq_remaining = 17833;
    pause_remaining = 134;
    auto_key = false;

    auto rom = [&](const std::string &file, int b) {
        auto data = bytes(assets / "roms" / file);
        if (data.size() != size_t((b == 7 || b == 8 || b == 33) ? 8192 : 16384))
            throw std::runtime_error("Unexpected ROM size: " + file);
        std::copy(data.begin(), data.end(), brom[b]);
    };
    rom("R30U8.CPU", 3);
    rom("R31U15.CPU", 4);
    rom("R32U26.CPU", 5);
    rom("rom_34.u45", 7);
    rom("rom_35.u52", 8);
    for (int n = 0; n < 19; ++n) {
        int chip = n % 2 ? 19 + n / 2 : 4 + n / 2;
        rom("R" + std::to_string(n + 1) + "U" + std::to_string(chip) + ".ROM", (n % 2 ? 19 : 9) + n / 2);
    }
    rom("R25U46.ROM", 33);
    auto p = bytes(assets / "roms/u10.82s137");
    if (p.size() != 1024)
        throw std::runtime_error("PROM size");
    std::copy(p.begin(), p.end(), prom.begin());
    auto nvfile = !nvram_file.empty() ? nvram_file : std::filesystem::exists(assets / "NVRAM-modern.bin") ? assets / "NVRAM-modern.bin"
                                                                       : assets / "NVRAM.BIN";
    if (std::filesystem::exists(nvfile)) {
        auto n = bytes(nvfile);
        if (n.size() != 1024)
            throw std::runtime_error("NVRAM size");
        std::copy(n.begin(), n.end(), nvram.begin());
    }
    bank(3, 0);
    bank(5, 0x4000);
    bank(7, 0x8000);
    bank(8, 0xe000);
    bank(33, 0x1c000);
    pc=irq_act=firq_act=0;
}
// A single transfer progresses either on stolen opportunities (old diagnostic)
// or alongside charged main E cycles. Completion remains the same external
// VGG PIA event; it never calls a CPU interrupt handler synchronously.
namespace {
void advance_dma(bool pre_advance) {
    if(!dma_remaining || --dma_remaining) return;
    SR_DIAGNOSTIC(if(blit_trace.is_open() && diagnostic_dma_source_hash!=dma_source_hash()) throw std::runtime_error("DMA source changed between trigger and completion");)
    const int width=blitter_reg[14], height=blitter_reg[15];
    blitter_reg[14]=std::max(1,width); blitter_reg[15]=std::max(1,height);
    blitter(1);
    blitter_reg[14]=width; blitter_reg[15]=height;
    vgg_pia.c1(0,true);
    SR_DIAGNOSTIC(if(board_observer) { board_event(pre_advance?"dma_release_pre_advance":"dma_release_after_advance"); board_signals(); })
    SR_DIAGNOSTIC(if(timing_observer) timing_observer("dma_complete",pc,0xcbb8,0,vertical);)
}
// This service runs even when the clock emits no CPU edge. Raster/FIELD and
// the independent sound board follow elapsed time. DMA retains the established
// diagnostic cost in E opportunities; its physical source is not reconstructed.
void advance_mame_time(unsigned ticks, bool e_edge) {
    field_phase+=std::uint64_t(ticks)*field_phase_units_per_master_tick;
    if(sound) pending_sound_ticks+=ticks;
    const auto events=raster.advance_master_ticks(ticks);
    vertical=raster.count(); hardware_field=raster.field_bit();
    // Sample the row before this edge's DMA/CPU writes. A later erase belongs
    // to the next scan of that row, not the immutable image handed to the host.
    overlay_scanout.advance(unsigned(vertical),vram.data(),colors.data()+paleta*16,ram[0xcbd0]&1);
    if (rf_disc) {
        rf_advance();
        const bool field=hardware_field==0; // CPU-facing FIELD sense is inverted.
        const bool window =
            (vertical >= receiver_window_on_count && vertical <= receiver_window_off_count)
            || (!field && vertical == receiver_extra_window_count_a);
        const bool clear = media::RfManchesterRam::counter_clear(unsigned(vertical), field);
        const int control=unsigned(field)|(unsigned(window)<<1)|(unsigned(clear)<<2);
        if (!rf_skip_redundant_receiver)
            rf_ram.board_control(rf_time(),unsigned(vertical),field,window);
        else if (control!=rf_previous_control)
            rf_ram.set_lines_after_advance(clear,window);
        if (rf_observer && (control!=rf_previous_control || vertical!=rf_previous_vertical)
            && (control!=rf_previous_control || vertical<=12))
            rf_observer('G', rf_time(), vertical, control, unsigned(raster.fields()&1));
        // On the reference trace, disc delivery is close to V10, not the
        // host's end-of-field callback. Wait for the board to finish clearing
        // the address counter; the packet still uses its own measured offsets.
        if (vertical==expander_pan_latch_count && vertical!=rf_previous_vertical) {
            // The final V0 before our source handoff comes before the usual
            // ROM pan writes. This is a field-level presentation approximation,
            // not a recreation of the analog U37B capture edge.
            if(collect_rf_display) rf_display_pan_at_v0=rf_output_pan();
            rf_pan_event('K', unsigned(cuadro));
        }
        if (rf_publish_at_v10 && vertical==receiver_source_handoff_count && vertical!=rf_previous_vertical) {
            rf_new_field();
            rf_pan_event('L', unsigned(cuadro));
            if (collect_rf_display) {
                const auto relative = std::int64_t(cuadro) - rf_disc->first_picture;
                rf_scans[0]=rf_scans[1];rf_scans[1]=rf_scans[2];
                rf_scans[2]={raster.fields(),cuadro,rf_display_pan_at_v0,
                    !(ram[0xcbd0]&2),!rf_relocation.completed_field &&
                    relative>=0 && std::uint64_t(relative)<rf_disc->video_index.size()};
            }
        }
        rf_previous_vertical=vertical;
        rf_previous_control=control;
    } else disc_data.advance(ticks,vertical,unsigned(hardware_field),cuadro);
    mame_field_reset|=events.field_reset;
    SR_DIAGNOSTIC(if(board_observer && events.field_reset) board_event("field_edge");)
    if(events.end_screen_changed) {
        if(sound) sound->host.c1(0,raster.end_screen());
        else if(!raster.end_screen()) irq_act=1;
        SR_DIAGNOSTIC(if(board_observer) { board_event("end_screen_edge",0xc980,raster.end_screen()); board_signals(); })
        SR_DIAGNOSTIC(if(timing_observer) timing_observer("end_screen",pc,0xc980,raster.end_screen(),vertical);)
    }
    if(e_edge && dma_async) advance_dma(false);
    if(sound) { sync_sound(); irq_act=sound->host.irq(0)||sound->host.irq(1); }
    // While held, external interrupt lines still change. On a CPU edge the
    // callback applies them before the bus access, preserving the old ordering.
    if(!e_edge) set_main_lines(irq_act!=0,vgg_pia.irq(0));
    SR_DIAGNOSTIC(if(board_observer) board_signals();)
}
} // namespace
// One call runs a complete board field. A host clock or missed display
// deadline must not reorder a bus access, DMA completion, or interrupt.
VideoRequest tick(const Input &controls) {
    if (field_timing) {
        input(controls);
        if (rf_disc && !rf_publish_at_v10 && !rf_have_field) rf_new_field();
        // Retain the CPU's non-reentrancy guard across this scheduler interval.
        // All CPU edge grants and peripheral/bus ordering below stay unchanged;
        // only repeated guard and bus-binding checks leave the dispatch hot path.
        std::optional<mame::Cpu::Execution> main_execution;
        if(!main_mame)throw std::logic_error("MAME CPU must be configured before execution");
        main_execution.emplace(*main_mame);
        for (;;) {
            if (field_cycle_budget) {
                if (sound) irq_act = sound->host.irq(0) || sound->host.irq(1);
                firq_act = vgg_pia.irq(0); // VGG IRQB belongs to main IRQ (PIF side still stubbed).
            }
            // A diagnostic instruction-complete grant allows the trigger's
            // remaining CPU states to finish before charging any DMA cycles.
            if(dma_remaining && !dma_granted && main_mame && main_mame->at_boundary()) {
                dma_granted=true;
                SR_DIAGNOSTIC(if(board_observer) board_event("dma_grant_boundary");)
            }
            const bool halted = field_cycle_budget && dma_remaining && dma_granted && !dma_async;
            const int instruction_pc = pc;
            main_instruction_active = false;
            if(!mame_cycle_pending) mame_field_reset = false;
            if (main_mame) {
                // Zero-cycle dispatches finish the work preceding the reserved
                // edge. They must see the pre-edge interrupt inputs, just as
                // they did when time advanced inside the charged-cycle hook.
                if(!mame_cycle_pending) { pending_irq=irq_act!=0; pending_firq=firq_act!=0; }
                set_main_lines(pending_irq,pending_firq);
                SR_DIAGNOSTIC(if(board_observer) board_signals();)
            }
            bool cpu_edge=true;
            if(main_mame && !mame_cycle_pending) {
                // Stop at every CPU opportunity, sound edge, capture-counter
                // transition and FIELD boundary. Nothing can observe the idle
                // ticks between these deadlines. Per-tick observers keep their
                // original sampling cadence. Pre-edge interrupt inputs above
                // remain reserved until the charged CPU dispatch completes.
                // A sound edge is independently observable even while E is held.
                const auto limit=master_scheduler.cached() SR_DIAGNOSTIC(&& !board_observer && !execution_observer)
                    ? std::min({unsigned(MasterScheduler::ticks_per_sound_cycle-master_scheduler.ticks()%MasterScheduler::ticks_per_sound_cycle),raster.service_ticks(),rf_disc?rf_service():disc_data.service_ticks()}) : 1u;
                const auto step=master_scheduler.next(limit);
                cpu_edge=step.cpu_edge;
                if(cpu_edge) ++field_cycles;
                advance_mame_time(step.ticks,cpu_edge);
                mame_cycle_pending=cpu_edge;
            }
            const int cycles = !cpu_edge ? 0 : (halted ? 1 : main_execution->resume());
            if(main_mame && cycles) mame_cycle_pending=false;
            main_instruction_active = false;
            SR_DIAGNOSTIC(if(board_observer && main_mame) {
                board_signals();
                if(trace_rti && main_mame->at_boundary()) {
                    board_event("rti_end"); trace_rti=false;
                }
            })
            SR_DIAGNOSTIC(if (execution_observer) execution_observer(instruction_pc, cycles, halted);)
            SR_DIAGNOSTIC(if (!halted && !main_mame) ++field_instructions;)
            if (halted && cpu_edge) {
                SR_DIAGNOSTIC(++dma_cycles;)
                advance_dma(true);
            }
            const auto period=field_period_units;
            const bool field_reset=mame_field_reset;
            // A zero-cycle MAME dispatch only finishes internal computation.
            // Keep its already issued opportunity until one cycle is consumed;
            // neither advance time again nor return a partially consumed edge.
            if(main_mame && mame_cycle_pending) continue;
            if (field_cycle_budget ? field_reset : field_phase >= period) {
                field_phase -= period;
                ++total_refreshes;
                if (!field_cycle_budget) vertical = 255 - int(field_phase * 256 / period);
                refresh = 1;
                field_irq_raised = false;
                SR_DIAGNOSTIC(if (timing_observer)
                    timing_observer("vertical_wrap", pc, 0xcba0, vertical, vertical);)
                sync_sound();
                if (sound) {
                    const auto block = sound->take_audio();
                    field_audio_reservoir.insert(field_audio_reservoir.end(), block.begin(), block.end());
                    // Pin mode can end between 2 MHz sound edges. Deliver only
                    // samples whose complete integration interval has elapsed.
                    const auto target = main_mame && master_scheduler.pin_mode()
                        ? (master_scheduler.ticks()/MasterScheduler::ticks_per_sound_cycle)*disc_audio_sample_rate_hz/board_clock::sound_e_hz
                        : total_refreshes * disc_audio_sample_rate_hz * ntsc_rate_denominator / ntsc_field_rate_numerator;
                    const auto count = size_t(target - field_audio_samples);
                    if (field_audio_reservoir.size() < count)
                        throw std::runtime_error("Field sound clock underrun");
                    sound_audio.insert(sound_audio.end(), field_audio_reservoir.begin(),
                                       field_audio_reservoir.begin() + count);
                    field_audio_reservoir.erase(field_audio_reservoir.begin(),
                                               field_audio_reservoir.begin() + count);
                    field_audio_samples = target;
                }
                auto result=presentation();
                if (rf_disc && !rf_publish_at_v10) rf_new_field();
                return result;
            }
            if (!field_cycle_budget) vertical = 255 - int(field_phase * 256 / period);
        }
    }
    throw std::logic_error("Select board timing before CPU execution");
}

#if SR_DIAGNOSTICS
TimingState timing_state() {
    return {field_instructions,field_cycles,total_refreshes,dma_cycles,dma_count};
}
#endif

void use_field_timing(bool enabled, bool nominal_cycle_budget) {
    if(!enabled || !nominal_cycle_budget)
        throw std::invalid_argument("Only cycle-based MAME board timing is supported");
    field_timing=field_cycle_budget=true;
}
void use_mame_main_cpu() {
    if (!field_timing || !field_cycle_budget || field_cycles)
        throw std::logic_error("MAME main CPU requires nominal timing selected before execution");
    // CPU U40 /HALT (pin 40) is pulled high. VGG HALT owns video resources
    // and signals completion through its PIA; it is not a CPU-wide stall.
    dma_async=true;
    master_scheduler.reset(); mame_cycle_pending=false;
    pending_sound_ticks=sound_tick_remainder=0;
    main_mame = std::make_unique<mame::Cpu>();
    main_mame->read = [](std::uint16_t a, mame::Cpu::Access access) {
        SR_DIAGNOSTIC(if (timing_observer && access == mame::Cpu::Access::Vector && (a == 0xfff8 || a == 0xfff6))
            timing_observer(a == 0xfff8 ? "irq_vector" : "firq_vector",pc,a,0,vertical);)
        SR_DIAGNOSTIC(if(board_observer && access == mame::Cpu::Access::Vector && (a==0xfff8 || a==0xfff6))
            board_event(a==0xfff8 ? "irq_vector" : "firq_vector",a,0);)
        if(a>=0xcc00 && a<0xd000 && !startup_ready())++startup_nvram_accesses;
        auto value=std::uint8_t(peekb(a));
        // Recognize the completed startup drawing visit only on the selected
        // external program bank. Compare against the user's ROM, never a copy
        // of the game's encoded text in the executable.
        if(!startup_message_field && a==0x69e4 && pc==0x5e62 && bancoroms==0 &&
           std::equal(ram.begin()+0x69d7,ram.begin()+0x69e5,brom[5]+0x29d7))
            startup_message_field=total_refreshes;
        SR_DIAGNOSTIC(if(diagnostic_row_ready && a==0xcba0 && pc==0xeafb) {
            const auto x=main_mame->registers().x;
            value=std::uint8_t(ram[(x+5)&65535]+ram[(x+7)&65535]);
            SR_DIAGNOSTIC(if(board_observer) board_event("row_ready_override",a,value);)
        })
        SR_DIAGNOSTIC(if(board_observer) {
            if(access==mame::Cpu::Access::Opcode && value==0x3b) {
                trace_rti=true; board_event("rti_begin",a,value);
            }
            if((a>=0xc980 && a<=0xc983) || (a>=0xcb80 && a<=0xcb83))
                board_event("bus_read_post",a,value);
            if((a==0xcba0 || a==0xcb90) &&
               (pc!=board_raster_pc || a!=board_raster_address || value!=board_raster_value)) {
                board_raster_pc=pc; board_raster_address=a; board_raster_value=value;
                board_event("raster_read_post",a,value);
            }
            board_signals();
        })
        return value;
    };
    main_mame->write = [](std::uint16_t a, std::uint8_t v) {
        SR_DIAGNOSTIC(const auto previous_dma=dma_count;)
        pokeb(a,v);
        SR_DIAGNOSTIC(if(board_observer) {
            const auto y=main_mame->registers().y;
            if(a==0xa101 || a==0xa100 || a==0xa114 || a==0xaf00 ||
               (a>=0xa6ca && a<=0xa6d2) || a==std::uint16_t(y+4) || a==std::uint16_t(y+5) ||
               (a>=0xc980 && a<=0xc983) || (a>=0xcb80 && a<=0xcb83))
                board_event("bus_write_post",a,v);
            if(a>=0xa82d && a<0xac1c) board_event("queue_write",a,v);
            if(a==0xcbb8 && dma_count!=previous_dma) board_event("dma_request",a,v);
            board_signals();
        })
    };
    main_mame->illegal = [](std::uint16_t address) {
        throw std::runtime_error("Illegal main CPU opcode near decimal PC " + std::to_string(address));
    };
    main_mame->instruction = [](std::uint16_t address) {
        pc=address; SR_DIAGNOSTIC(++field_instructions;)
        // Observe real ROM visits without reading devices or changing scheduling.
        // Bank is included because a banked address alone does not identify code.
        SR_DIAGNOSTIC(if(timing_observer && (address==0x087b || address==0x1d0d ||
            address==0x469d || address==0x46a3 || address==0xe6c8 || address==0xe702))
            timing_observer("gameplay_marker",address,-1,bancoroms,vertical);)
        SR_DIAGNOSTIC(if(board_observer) {
            // Task visits, delay decrement/continuation and field-window exits.
            if(address==0x5c1b || address==0x5c2b || address==0x5c32 || address==0x5c34 ||
               address==0x3244 || address==0x3296 || address==0xe104 || address==0xe12a ||
               address==0xe150 || address==0xe0ef || address==0xe160 ||
               address==0xe6c8 || address==0xe702 || address==0xeab4 || address==0xf494 ||
               address==0xea28 || address==0xea93 || address==0xe3db || address==0xead9 || address==0xeaf7 || address==0xeb00 || address==0xeb15 ||
               address==0x087b || address==0x1d0d || address==0x469d || address==0x46a3)
                board_event("rom_marker",address,0);
        })
    };
    // Time has already advanced in the external scheduler. Apply updated
    // interrupt inputs at the existing pre-bus callback boundary. In particular,
    // do not move free-running interrupt selection ahead of the old boundary.
    main_mame->cycle = [] { set_main_lines(irq_act!=0,vgg_pia.irq(0)); };
    main_mame->reset();
}
static void configure_clock_inputs(std::vector<ClockInputEvent> events) {
    if(!main_mame || field_cycles || master_scheduler.ticks())
        throw std::logic_error("Clock pin diagnostics require MAME before execution");
    const auto image=bytes(loaded_assets/"roms/u114.82s123");
    if(image.size()!=32) throw std::runtime_error("U114 clock PROM must contain 32 bytes");
    std::array<std::uint8_t,32> clock_prom{};
    std::copy(image.begin(),image.end(),clock_prom.begin());
    master_scheduler.pin_inputs(clock_prom,std::move(events));
}
static void configure_sync_inputs(VggSyncInputs::Wiring wiring, std::function<bool(std::uint64_t)> waveform) {
    configure_clock_inputs({});
    const auto image=bytes(loaded_assets/"roms/u114.82s123");
    std::array<std::uint8_t,32> prom{};std::copy(image.begin(),image.end(),prom.begin());
    master_scheduler.sync_inputs(prom,wiring,std::move(waveform));
}
static void configure_capture_counter(unsigned variant);
static void configure_sync_inputs(VggSyncInputs::Wiring wiring, DiscSyncWaveform waveform);
void use_disc_sync_timing(bool inhibition) {
    use_field_timing(true,true);
    use_mame_main_cpu();
    configure_capture_counter(CapturedCounter::center);
    // Use the photographed rework and a representative chosen from the
    // electrical/capture envelope, before gameplay testing. Sync follows disc
    // physical time; neither ROM progress nor the host refresh rate retimes it.
    if(inhibition) configure_sync_inputs(VggSyncInputs::Wiring::PhotographedRework,DiscSyncWaveform{});
    else configure_sync_inputs(VggSyncInputs::Wiring::PhotographedRework,[](std::uint64_t){return true;});
}
static void configure_sync_inputs(VggSyncInputs::Wiring wiring, DiscSyncWaveform waveform) {
    configure_sync_inputs(wiring,std::function<bool(std::uint64_t)>(std::move(waveform)));
    master_scheduler.cache_periodic_sync(disc_sync_data::period);
}

#if SR_DIAGNOSTICS
MasterTimeState master_time_state() {
    return {master_scheduler.ticks(),master_scheduler.cpu_edges(),main_mame?main_mame->cycles():0,
        master_scheduler.pin_mode(),master_scheduler.e(),master_scheduler.inhibited(),
        master_scheduler.outputs(),master_scheduler.divider6()};
}
#endif

#if SR_DIAGNOSTICS
bool field_timing_enabled() {
    return field_timing;
}
#endif

#if SR_DIAGNOSTICS
void diagnostic_shared_model(const char *name) {
    if(!main_mame || !field_cycle_budget) throw std::logic_error("Shared-model probe requires MAME diagnostics");
    const std::string probe(name);
    if(probe=="legacy-dma-stall") {
        dma_async=false;
    } else if(probe=="async-dma" || probe=="async-dma-reset" || probe=="async-observed-counter" || probe=="async-observed-counter-reset") {
        if(probe=="async-observed-counter" || probe=="async-observed-counter-reset") diagnostic_shared_model("observed-counter");
        dma_async=true;
    } else if(probe=="observed-counter" || probe=="observed-counter-reset" || probe=="observed-counter-later") {
        if(raster.phase()>=60000) throw std::logic_error("Observed counter must activate at physical field origin");
        const bool before=raster.end_screen();
        raster.diagnostic_observed(probe=="observed-counter-later");
        vertical=raster.count(); hardware_field=raster.field_bit();
        if(sound) sound->host.c1(0,raster.end_screen());
        SR_DIAGNOSTIC(if(board_observer && before!=raster.end_screen()) board_event("end_screen_edge",0xc980,raster.end_screen());)
    } else if(probe=="boundary" || probe=="boundary-onecycle") {
        diagnostic_boundary_grant=true;
        // Keep an already granted transfer unchanged at the activation point.
        if(probe=="boundary-onecycle") diagnostic_dma_intervention(0,0,0);
    } else if(probe=="row-ready" || probe=="row-ready-onecycle") {
        diagnostic_row_ready=true;
        if(probe=="row-ready-onecycle") diagnostic_dma_intervention(0,0,0);
    } else if(probe=="count256" || probe=="count264") {
        const bool before=raster.end_screen();
        raster.diagnostic_counts(probe=="count256"?512:528);
        vertical=raster.count();
        if(sound) sound->host.c1(0,raster.end_screen());
        SR_DIAGNOSTIC(if(board_observer && before!=raster.end_screen()) board_event("end_screen_edge",0xc980,raster.end_screen());)
    } else throw std::invalid_argument("Unknown shared-model probe");
    SR_DIAGNOSTIC(if(board_observer) board_event("shared_model_intervention");)
}
#endif

static void configure_capture_counter(unsigned variant) {
    if(!main_mame || !field_cycle_budget || raster.phase()>=60000)
        throw std::logic_error("Capture counter requires nominal MAME at field origin");
    const bool before=raster.end_screen();
    raster.select_capture(variant);
    vertical=raster.count(); hardware_field=raster.field_bit();
    if(sound) sound->host.c1(0,raster.end_screen());
    SR_DIAGNOSTIC(if(board_observer && before!=raster.end_screen()) board_event("end_screen_edge",0xc980,raster.end_screen());)
}

#if SR_DIAGNOSTICS
void diagnostic_raster_phase(int cycles) {
    if(!main_mame || !field_cycle_budget || cycles < -2048 || cycles > 2048)
        throw std::invalid_argument("Raster phase requires MAME diagnostics and +/-2048 cycles");
    const bool before=raster.end_screen();
    raster.diagnostic_phase(cycles); vertical=raster.count();
    // Synchronize the real PIA pin even if activation itself crosses a threshold.
    if(sound) sound->host.c1(0,raster.end_screen());
    SR_DIAGNOSTIC(if(board_observer) {
        board_event("raster_intervention",0xcba0,cycles);
        if(before!=raster.end_screen()) board_event("end_screen_edge",0xc980,raster.end_screen());
        board_signals();
    })
}
#endif

#if SR_DIAGNOSTICS
void diagnostic_dma_intervention(unsigned padding_percent, unsigned drawing_percent, unsigned release_tail) {
    if(!main_mame || !field_cycle_budget) throw std::logic_error("DMA intervention requires MAME nominal diagnostics");
    if(padding_percent>400 || drawing_percent>400 || release_tail>64)
        throw std::invalid_argument("DMA intervention outside diagnostic bounds");
    diagnostic_padding_percent=padding_percent; diagnostic_drawing_percent=drawing_percent;
    diagnostic_release_tail=release_tail;
    SR_DIAGNOSTIC(if(board_observer) board_event("intervention");)
}
#endif

#if SR_DIAGNOSTICS
void observe_board(std::function<void(const BoardTrace &)> observer) {
    if(observer && !main_mame) throw std::logic_error("Board trace requires the MAME main CPU");
    SR_DIAGNOSTIC(if(!observer && board_observer) board_event("trace_end");)
    board_observer=std::move(observer); board_signals_valid=false;
    board_raster_pc=board_raster_address=board_raster_value=-1;
    SR_DIAGNOSTIC(if(board_observer) {
        board_event("trace_begin"); board_signals();
        // Seed the ring and its control words from backing RAM. These are
        // observation rows, never emulated bus reads or PIA acknowledgements.
        for(unsigned a=0xa82d;a<0xac1c;++a) board_event("queue_seed",a,ram[a]);
    })
}
#endif

#if SR_DIAGNOSTICS
void observe_execution(std::function<void(int, unsigned, bool)> observer) {
    execution_observer = std::move(observer);
}
#endif

#if SR_DIAGNOSTICS
void observe_timing(std::function<void(const char *, int, int, int, int)> observer, bool all_ram) {
    timing_observer = std::move(observer);
    observe_all_ram = all_ram;
    disc_data.observe_publication(timing_observer?std::function<void(unsigned,unsigned)>([](unsigned a,unsigned v) {
        timing_observer("disc_publication",pc,0xcb00+int(a),int(v),vertical);
    }):std::function<void(unsigned,unsigned)>{});
}
#endif

void composite(std::vector<std::uint32_t> &screen, const std::vector<std::uint32_t> &video) {
    capture_overlay().composite(screen,video);
}
OverlaySnapshot capture_overlay() {
    if(main_mame && field_cycle_budget && overlay_scanout.has_rows())return overlay_scanout.snapshot();
    // Untimed probes and historical compatibility modes still expose live VRAM.
    OverlaySnapshot result;
    std::copy_n(vram.begin(),result.bytes.size(),result.bytes.begin());
    for(auto& row:result.rows) {
        std::copy_n(colors.begin()+paleta*16,16,row.palette.begin());
        row.opaque=ram[0xcbd0]&1;
    }
    return result;
}
void save(const std::filesystem::path &p) {
    std::ofstream f(p, std::ios::binary);
    if (!f)
        throw std::runtime_error("Cannot save NVRAM");
    for (int n = 0; n < 1024; ++n)
        f.put(char(nvram[n]));
    f.close();
    if (!f)
        throw std::runtime_error("Cannot finish saving NVRAM");
}
int program_counter() {
    if(main_mame) return main_mame->registers().pc;
    return pc;
}
namespace {
void checkpoint(StateArchive& a) {
    if(!main_mame || !sound || main_instruction_active || (!a.loading && (!field_cycle_budget || !dma_async)))
        throw std::runtime_error("Checkpoint requires idle production board owner");
    // CMOS belongs to the current launch, not the pre-CMOS startup checkpoint.
    a(ram,vram,overlay_scanout,blitter_reg,colors,bancoroms,colormask,paleta,expander,
      cuadro,play,capture,tempframe,vertical,seek_pending,synthetic_seek_step,dips,control1,control2,
      cc,dd,displacement,refresh,steer,accel,irq_remaining,pause_remaining,auto_key,
      sound_phase,pending_sound_instructions,total_refreshes,startup_message_field,
      field_timing,field_cycle_budget,field_irq_raised,mame_cycle_pending,pending_irq,pending_firq,
      pending_sound_ticks,sound_tick_remainder,mame_field_reset,dma_remaining,dma_granted,dma_async,
      hardware_field,field_phase,field_cycles,field_audio_samples,field_audio_reservoir,sound_audio,
      pc,irq_act,firq_act,startup_nvram_accesses);
    raster.checkpoint(a);
    if(rf_disc) {
        rf_ram.checkpoint(a,rf_disc->fields);
        a(rf_have_field,rf_relocation.target,rf_relocation.completed_field,rf_ack_field,
          rf_previous_vertical,rf_previous_control,rf_display_pan_at_v0);
        for(auto& scan:rf_scans)a(scan.epoch,scan.picture,scan.pan,scan.expand,scan.valid);
    } else disc_data.checkpoint(a);
    master_scheduler.checkpoint(a);
    vgg_pia.checkpoint(a);main_mame->checkpoint(a);sound->checkpoint(a);
    SR_DIAGNOSTIC(a(field_instructions,dma_cycles,dma_count);)
}
}
std::vector<unsigned char> startup_checkpoint() {StateArchive a;checkpoint(a);return a.take();}
void restore_startup_checkpoint(const std::vector<unsigned char>& bytes) {
    StateArchive a(bytes);checkpoint(a);a.finish();
}
std::array<std::uint8_t,32> startup_identity() {
    if(!sound)throw std::runtime_error("Startup identity requires sound board");
    // The supported ROM has not accessed CMOS at this milestone. Its normal
    // validation/settings initialization at F1B5/89B9/F1BB follows the cached
    // display delay. NVRAM is therefore a fresh launch input, not cache identity.
    StateArchive a;bool indexed=rf_disc.has_value();
    bool fast_ptm=std::getenv("SR_EXPERIMENT_FAST_PTM")!=nullptr;
    a(brom,prom,sound->rom,indexed,fast_ptm);
    if(rf_disc) {
        // Seek and receiver state depend on the validated logical index and
        // publication schedule. Decoded host pictures and PCM are reopened.
        a(rf_disc->first_picture,rf_disc->video_index,rf_publish_at_v10,rf_defer_search_ack,
          rf_pair_steps,rf_skip_redundant_receiver,collect_rf_display);
        for(auto& field:rf_disc->fields) {
            a(field.length,field.write_ticks);
            if(field.length)a.bytes(field.bytes.data(),field.length);
        }
    } else {
        a(loaded_disc_identity);disc_data.identity(a);
    }
    master_scheduler.identity(a);
    return sha256_bytes(a.take());
}
unsigned startup_persistent_accesses() {return startup_nvram_accesses;}
bool startup_ready() {
    // Allow the glyph's queued DMA and a complete raster scan to finish before
    // publishing the page. This is emulated field time, never a host timeout.
    return startup_message_field && total_refreshes>=startup_message_field+2;
}

#if SR_DIAGNOSTICS
void observe_disc_commands(std::function<void(int, int)> observer) {
    disc_observer = std::move(observer);
}
#endif

#if SR_DIAGNOSTICS
void trace_blits(const std::filesystem::path &output) {
    blit_trace.open(output);
    SR_DIAGNOSTIC(if (!blit_trace)
        throw std::runtime_error("Cannot open blitter trace");)
    blit_trace << "pc,frame,control,solid,source,destination,width,height,prom_bank,graphics_bank\n";
}
#endif



#if SR_DIAGNOSTICS
DiagnosticState diagnostic_state() {
    // Read backing arrays directly: diagnostic sampling must not trigger I/O reads.
    auto hash = [](const auto &data, size_t count) {
        std::uint64_t result = 14695981039346656037ull;
        for (size_t i = 0; i < count; ++i) {
            result ^= data[i] & 255;
            result *= 1099511628211ull;
        }
        return result;
    };
    if(main_mame) {
        const auto r=main_mame->registers();
        return {r.a,r.b,r.x,r.y,r.u,r.s,r.dp,r.cc,hash(ram,0x20000),hash(vram,0xa000),hash(nvram,0x400)};
    }
    throw std::logic_error("MAME CPU is not configured");
}
unsigned diagnostic_rom_bank() {return unsigned(bancoroms);}
#endif

int frame_number() {
    return cuadro;
}
void load_disc_data(const std::filesystem::path &video,const std::filesystem::path &sidecar) {
    if(!main_mame || !field_cycle_budget || field_cycles || rf_disc)
        throw std::logic_error("Disc data requires ordinary timing before CPU execution");
    const auto file=sidecar.empty()?std::filesystem::path(video).concat(".biphase"):sidecar;
    load_disc_data(VerifiedDiscData(file,video));
}
void load_rf_disc_data(const media::RfBundle& bundle) {
    if(!main_mame || !field_cycle_budget || field_cycles || disc_data.loaded())
        throw std::logic_error("RF data requires a freshly reset disc-timed board");
    if(bundle.video_index.empty() || bundle.fields.size()!=bundle.video_index.size()*2)
        throw std::invalid_argument("RF fields do not pair with indexed pictures");
    for (const auto& f : bundle.fields)
        if (f.length>f.bytes.size() || f.write_ticks.size()!=f.length)
            throw std::invalid_argument("Invalid RF field publication schedule");
    rf_disc=bundle; rf_ram={}; rf_have_field=false;
    trace_rf_pan = std::getenv("SR_EXPERIMENT_RF_PAN_TRACE") != nullptr;
    collect_rf_display = std::getenv("SR_EXPERIMENT_RF_GPU") != nullptr;
    rf_display_pan_at_v0=0;
    rf_scans={};
    rf_publish_at_v10=std::getenv("SR_EXPERIMENT_RF_V10")!=nullptr;
    rf_defer_search_ack=std::getenv("SR_EXPERIMENT_RF_SEARCH_ACK")!=nullptr;
    rf_pair_steps=std::getenv("SR_EXPERIMENT_RF_PAIR_STEPS")!=nullptr;
    rf_skip_redundant_receiver=std::getenv("SR_EXPERIMENT_RF_FAST_RECEIVER")!=nullptr;
    rf_previous_vertical=rf_previous_control=-1;
}
void observe_rf_disc(RfTrace observer) { rf_observer=std::move(observer); }
void load_disc_data(const VerifiedDiscData& data) {
    if(!main_mame || !field_cycle_budget || field_cycles || rf_disc)
        throw std::logic_error("Disc data requires ordinary timing before CPU execution");
    disc_data.load(data.packets());
    loaded_disc_identity=data.identity();
}
#if SR_DIAGNOSTICS
void diagnostic_disc_publication(int ticks,int offset,bool swap) {disc_data.phase(ticks);disc_data.mapping(offset,swap);}
void diagnostic_disc_data(const std::filesystem::path &packets) {
    auto data = packets.empty() ? std::vector<unsigned char>{} : bytes(packets);
    if (!packets.empty() && (data.empty() || data.size() % 42))
        throw std::runtime_error("Disc data must contain whole 42-byte packets");
    disc_packets = std::move(data);
    disc_data.clear();
    captured_disc_data = true;
}
#endif
int read_memory(int a) {
    return peekb(a);
}
void write_memory(int a, int v) {
    pokeb(a, v);
}



#if SR_DIAGNOSTICS
void diagnostic_clock_inputs(std::vector<ClockInputEvent> events) { configure_clock_inputs(std::move(events)); }
void diagnostic_sync_inputs(VggSyncInputs::Wiring wiring, std::function<bool(std::uint64_t)> wave) { configure_sync_inputs(wiring,std::move(wave)); }
void diagnostic_sync_inputs(VggSyncInputs::Wiring wiring, DiscSyncWaveform wave) { configure_sync_inputs(wiring,std::move(wave)); }
void diagnostic_capture_counter(unsigned variant) { configure_capture_counter(variant); }
#endif
} // namespace sr

