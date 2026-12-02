#pragma once
#include "board_clock.hpp"
#include "state_archive.hpp"
#include "vgg_clock.hpp"
#include "vgg_sync_inputs.hpp"
#include <algorithm>
#include <functional>
#include <optional>
#include <stdexcept>
#include <vector>
#include <utility>

namespace sr {
// Electrical inputs for isolated diagnostics, never an inferred sync waveform.
struct ClockInputEvent {
    std::uint64_t tick;
    bool data, clear_n, stop_time;
};

// Physical time belongs to the caller, not to a CPU cycle callback. The default
// keeps the established 1 us diagnostic service cadence. Pin mode resolves the
// existing U115/U116 model at 24 MHz and emits a CPU opportunity on E falling.
// This is a cycle-level CPU adapter; it does not implement E/Q bus-phase timing.
class MasterScheduler {
    std::uint64_t time=0, edges=0;
    std::optional<QualifiedVggClock> clock;
    std::vector<ClockInputEvent> inputs;
    std::size_t cursor=0;
    bool data=false, clear_n=false, stop_time=false;
    std::optional<VggSyncInputs> sync;
    std::function<bool(std::uint64_t)> hsync;
    bool disk_h_n=true;
    VggSyncInputs::Pins sync_pins{};
    // Compile only a caller-declared periodic source. Retain its startup
    // transient and require equality of every feedback latch at a period
    // boundary before reusing the loop. Arbitrary/loss waveforms stay live.
    std::vector<std::uint16_t> schedule;
    // Inclusive distance to the next E falling edge, capped at 255 ticks.
    // Short service horizons can jump directly to their exact final pin sample.
    // Longer diagnostic requests retain the per-tick traversal below.
    std::vector<std::uint8_t> edge_distance;
    std::size_t schedule_cursor=0, loop_begin=0;
    std::uint16_t sample=0;
    std::uint16_t pin_sample(bool edge=false) const {
        return clock->state().outputs() | (clock->state().divider6()<<8) |
            (clock->inhibit()<<9) | (disk_h_n<<10) | (sync->q117_level()<<11) |
            (sync_pins.data<<12) | (sync_pins.clear_n<<13) | (edge<<14);
    }
    // A settled PROM loop has few state transitions. Bound the feedback
    // solve so incorrect wiring cannot hang an emulated master tick.
    static constexpr unsigned feedback_settle_limit = 16;
    static constexpr unsigned initial_prom_output = 0x04;
    bool drive(bool twelve) {
        const bool before=clock->state().e();
        if(sync) {
            // Close U117 -> U116 -> PROM -> E feedback at each electrical
            // transition. External sync settles before the oscillator changes.
            for(unsigned n=0;n<feedback_settle_limit;++n) {
                const auto output=clock->state().outputs();
                const auto div=clock->state().divider6();
                const auto iq=clock->inhibit(), sq=sync->q117_level();
                sync_pins=sync->drive(clock->state().e(),disk_h_n);
                clock->drive(twelve,VggSyncInputs::stop_time(output),sync_pins.data,sync_pins.clear_n);
                if(output==clock->state().outputs() && div==clock->state().divider6() &&
                   iq==clock->inhibit() && sq==sync->q117_level()) break;
                if(n+1==feedback_settle_limit) throw std::runtime_error("Sync feedback did not settle");
            }
        } else clock->drive(twelve,stop_time,data,clear_n);
        return before && !clock->state().e();
    }
public:
    void identity(StateArchive& a) {a(schedule,edge_distance,loop_begin);}
    void checkpoint(StateArchive& a) {
        if(schedule.empty())throw std::runtime_error("Checkpoint requires compiled production clock");
        a(time,edges,schedule_cursor,sample);
        if(schedule_cursor>=schedule.size())throw std::runtime_error("Clock checkpoint cursor");
    }
    // One 2 MHz sound E cycle spans twelve ticks of the 24 MHz master.
    // Main CPU opportunities instead come from the VGG PROM's E output.
    static constexpr unsigned ticks_per_us=board_clock::master_ticks_per_microsecond;
    static constexpr unsigned ticks_per_sound_cycle=board_clock::master_ticks_per_sound_cycle;
    struct Step { unsigned ticks; bool cpu_edge; };
    void reset() { *this=MasterScheduler{}; }
    void pin_inputs(std::array<std::uint8_t,32> prom, std::vector<ClockInputEvent> events) {
        if(time) throw std::logic_error("Clock inputs must be selected before execution");
        for(std::size_t i=1;i<events.size();++i)
            if(events[i].tick<=events[i-1].tick)
                throw std::invalid_argument("Clock input times must be strictly increasing");
        // 04 with divider low is on the measured free-running PROM loop. With
        // raw 12 MHz initially low, its first E fall is tick 24. This fixes a
        // diagnostic epoch; it is not a reconstruction of power-on reset.
        sync.reset(); hsync={};
        schedule.clear(); edge_distance.clear(); schedule_cursor=loop_begin=0;
        clock.emplace(prom); clock->begin(initial_prom_output,false,false);
        inputs=std::move(events); cursor=0; edges=0;
        data=clear_n=stop_time=false;
        if(!inputs.empty() && inputs[0].tick==0) {
            const auto &e=inputs[cursor++];
            data=e.data;clear_n=e.clear_n;stop_time=e.stop_time;
            drive(false);
        }
    }
    void sync_inputs(std::array<std::uint8_t,32> prom,VggSyncInputs::Wiring wiring,
                     std::function<bool(std::uint64_t)> waveform) {
        if(!waveform) throw std::invalid_argument("Missing separated HSYNC waveform");
        pin_inputs(prom,{}); sync.emplace(wiring); sync->begin(false);
        hsync=std::move(waveform); disk_h_n=hsync(0); drive(false);
    }
    struct SyncState {bool h_n,q117,request,clear_n,stop,q;};
    SyncState sync_state() const {
        if(!schedule.empty()) return {bool(sample&1024),bool(sample&2048),bool(sample&4096),
            bool(sample&8192),VggSyncInputs::stop_time(outputs()),bool(outputs()&32)};
        return {disk_h_n,sync?sync->q117_level():true,
        sync_pins.data,sync_pins.clear_n,clock && VggSyncInputs::stop_time(outputs()),bool(outputs()&32)};}
    void cache_periodic_sync(unsigned period) {
        if(time || cached() || !sync || !period || (period&1))
            throw std::logic_error("Periodic sync cache requires an even period at startup");
        const auto initial=*this;
        auto previous=*this;
        std::vector<std::uint16_t> compiled;
        bool found=false;
        for(unsigned block=0;block<8 && !found;++block) {
            for(unsigned n=0;n<period;++n) {
                const auto step=next(); compiled.push_back(pin_sample(step.cpu_edge));
            }
            found=clock->same_pins(*previous.clock) && sync->same_pins(*previous.sync) &&
                disk_h_n==previous.disk_h_n && sync_pins.data==previous.sync_pins.data &&
                sync_pins.clear_n==previous.sync_pins.clear_n;
            previous=*this;
        }
        *this=initial;
        if(found) {
            loop_begin=compiled.size()-period;
            sample=pin_sample(); schedule=std::move(compiled);
            unsigned distance=255;
            for(std::size_t i=loop_begin;i<schedule.size();++i)
                if(schedule[i]&16384) { distance=std::min(std::size_t(255),i-loop_begin+1); break; }
            edge_distance.resize(schedule.size());
            for(std::size_t i=schedule.size();i-->0;) {
                distance=(schedule[i]&16384)?1:std::min(255u,distance+1);
                edge_distance[i]=std::uint8_t(distance);
            }
        }
        // Failure to close the state loop is a performance fallback, never a
        // reason to approximate the electrical state or change the waveform.
    }
    bool cached() const {return !schedule.empty();}
    Step next(unsigned limit=1) {
        if(!schedule.empty()) {
            if(limit && limit<=255) {
                const unsigned ticks=std::min(limit,unsigned(edge_distance[schedule_cursor]));
                auto endpoint=schedule_cursor+ticks-1;
                if(endpoint>=schedule.size()) endpoint=loop_begin+(endpoint-schedule.size())%(schedule.size()-loop_begin);
                sample=schedule[endpoint];
                schedule_cursor=endpoint+1;
                if(schedule_cursor==schedule.size()) schedule_cursor=loop_begin;
                const bool edge=sample&16384;
                time+=ticks; edges+=edge;
                return {ticks,edge};
            }
            unsigned ticks=0;
            do {
                sample=schedule[schedule_cursor++];
                if(schedule_cursor==schedule.size()) schedule_cursor=loop_begin;
                ++ticks;
            } while(ticks<limit && !(sample&16384));
            const bool edge=sample&16384;
            time+=ticks; edges+=edge;
            return {ticks,edge};
        }
        if(!clock) { time+=ticks_per_us; ++edges; return {ticks_per_us,true}; }
        ++time;
        bool edge=false;
        if(sync) {
            const bool next_h=hsync(time);
            if(next_h!=disk_h_n) {disk_h_n=next_h;edge=drive((time-1)&1);}
        }
        if(cursor<inputs.size() && inputs[cursor].tick==time) {
            const auto &e=inputs[cursor++];
            data=e.data;clear_n=e.clear_n;stop_time=e.stop_time;
            // External controls settle first at the previous oscillator level;
            // then the oscillator changes. Preserve assertion-created edges.
            edge=drive((time-1)&1);
        }
        edge=drive(time&1)||edge;
        edges+=edge;
        return {1,edge};
    }
    std::uint64_t ticks() const { return time; }
    std::uint64_t cpu_edges() const { return edges; }
    bool pin_mode() const { return clock.has_value(); }
    bool e() const { return !schedule.empty()?bool(sample&1):clock && clock->state().e(); }
    bool inhibited() const { return !schedule.empty()?bool(sample&512):clock && clock->inhibit(); }
    std::uint8_t outputs() const { return !schedule.empty()?std::uint8_t(sample):clock?clock->state().outputs():0; }
    bool divider6() const { return !schedule.empty()?bool(sample&256):clock && clock->state().divider6(); }
};
} // namespace sr
