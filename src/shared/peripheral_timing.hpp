#pragma once
#include "state_archive.hpp"
#include "build_config.hpp"
#include <cstdint>
#include <algorithm>
#if SR_DIAGNOSTICS
#include "observed_counter.hpp"
#endif
#include "captured_counter.hpp"
namespace sr {
// Diagnostic NTSC timeline in main 1 MHz E cycles. The schematic exposes the
// low eight bits of an ascending video-address counter, with a ninth bit.
// A uniform 262.5-count field is only an approximation: counter-clock logic,
// sync separator width and the half-line reset origin need reconstruction.
class RasterClock {
    std::uint64_t position = 0, resets = 0;
#if SR_DIAGNOSTICS
    std::uint64_t diagnostic_offset = 0;
    unsigned counts_twice=525;
    bool observed=false;
    ObservedCounter candidate;
#else
    static constexpr unsigned counts_twice=525;
#endif
    bool captured=false;
    CapturedCounter capture;
    // Zero requires the first advance to settle a newly selected capture model,
    // which may have been selected after some events in the current field.
    unsigned capture_service=0;
    unsigned next_capture_service() const {
        return std::min(unsigned((period-position+2499)/2500),capture.ticks_until_event(position,resets));
    }
public:
    void checkpoint(StateArchive& a) {
        a(position,resets,captured,capture_service);capture.checkpoint(a);
        SR_DIAGNOSTIC(a(diagnostic_offset,counts_twice,observed);)
    }
    static constexpr std::uint64_t period = 1000000ull * 1001;
    struct Events { bool field_reset, end_screen_changed; };
    void reset() { position = resets = 0; captured=false; capture_service=0; SR_DIAGNOSTIC(diagnostic_offset=0; counts_twice=525; observed=false;) }
#if SR_DIAGNOSTICS
    // Counterfactual count/ENDSCREEN phase relative to unchanged FIELD and clocks.
    void diagnostic_phase(int cycles) {
        const auto units=std::int64_t(cycles)*60000;
        diagnostic_offset=std::uint64_t((units%std::int64_t(period)+period)%period);
    }
    void diagnostic_counts(unsigned twice) { counts_twice=twice; }
    void diagnostic_observed(bool later=false) { captured=false; observed=true; candidate.begin(unsigned((resets&1)*128),later); }
    void diagnostic_capture(unsigned variant=0) { select_capture(variant); }
#endif
    // The capture-constrained counter is also the ordinary gameplay model.
    void select_capture(unsigned variant=0) { SR_DIAGNOSTIC(observed=false;) captured=true; capture.begin(unsigned((resets&1)*128),variant); capture_service=0; }
    bool capture_enabled() const {return captured;}
    const CapturedCounter &capture_state() const {return capture;}
#if SR_DIAGNOSTICS
    bool observed_enabled() const { return observed; }
    const ObservedCounter &observed_state() const { return candidate; }
#endif
    unsigned line() const { return captured?capture.line():SR_DIAGNOSTIC(observed?candidate.line():) unsigned(((position SR_DIAGNOSTIC(+ diagnostic_offset))%period) * counts_twice / (period * 2)); }
    unsigned count() const { return line() & 255; }
    // U80 /0 resets and /8 sets the vertical-blank SR latch. Its Q feeds
    // /ENDSCREEN. The decode ignores the ninth count bit, so it clears at
    // 256 before the incoming field reset as well as at count zero.
    bool end_screen() const { return captured?capture.end_screen():SR_DIAGNOSTIC(observed?candidate.end_screen():) count() >= 16; }
    unsigned field_bit() const { return captured?capture.field_bit():SR_DIAGNOSTIC(observed?candidate.field_bit():) (resets & 1) * 128; }
    std::uint64_t phase() const { return position; }
    std::uint64_t fields() const { return resets; }
    unsigned service_ticks() const {
        if(!captured) return 1; // Other diagnostic counter models retain their old service grid.
        return capture_service?capture_service:next_capture_service();
    }
    // Independent elapsed time on a 24 MHz grid. The established 1 us path
    // remains identical; pin diagnostics may service counters between E edges.
    Events advance_master_ticks(unsigned ticks) {
        if(captured && ticks<=service_ticks()) {
            const bool previous=end_screen();
            position+=std::uint64_t(ticks)*2500;
            const bool wrapped=position>=period;
            if(wrapped) {position-=period;++resets;}
            // No counter pin or field edge exists inside this service horizon.
            // Count down exact 24 MHz ticks; evaluate the capture only at the
            // endpoint instead of repeating divisions/searches at every CPU or
            // sound grant. Arbitrary diagnostic advances retain the loop below.
            if(capture_service && ticks && ticks<capture_service)capture_service-=ticks;
            else {capture.advance(position,resets);capture_service=next_capture_service();}
            return {wrapped,previous!=end_screen()};
        }
        if(ticks%24==0) return advance(ticks/24);
        const bool previous=end_screen();
        bool wrapped=false;
        for(unsigned n=0;n<ticks;++n) {
            position+=2500; // 60000 historical units per microsecond / 24.
            if(position>=period) { position-=period; ++resets; wrapped=true; }
            if(captured) capture.advance(position,resets);
            SR_DIAGNOSTIC(else if(observed) candidate.advance(position,resets);)
        }
        if(captured)capture_service=next_capture_service();
        return {wrapped,previous!=end_screen()};
    }
    // Call at instruction boundaries (or single E cycles while DMA owns bus).
    Events advance(unsigned cycles) {
        const bool previous = end_screen();
        if(SR_DIAGNOSTIC(observed ||) captured) {
            bool wrapped=false;
            for(unsigned n=0;n<cycles;++n) {
                position+=60000;
                if(position>=period) {position-=period;++resets;wrapped=true;}
                if(captured) capture.advance(position,resets); SR_DIAGNOSTIC(else candidate.advance(position,resets);)
            }
            if(captured && cycles)capture_service=next_capture_service();
            return {wrapped,previous!=end_screen()};
        }
        position += std::uint64_t(cycles) * 60000;
        const bool wrapped = position >= period;
        if (wrapped) { position -= period; ++resets; }
        return {wrapped, previous != end_screen()};
    }
};
// SC1/SC2 duration estimate from generic Williams hardware emulation:
// 4 MHz clocks = 4 + (SLOW ? 4*(accesses+2) : 2*(accesses+3)).
// https://github.com/mamedev/mame/blob/master/src/mame/williams/williamsblitter.cpp
// Control bit 2 is SLOW; the later SC2 does not have the early dimension-XOR bug.
// This is an estimate, not a measured Star Rider DMA waveform.
inline std::uint64_t blitter_halt_cycles(unsigned control, unsigned width, unsigned height) {
    const auto accesses = 2ull * std::max(1u, width & 255) * std::max(1u, height & 255);
    const auto clocks = 4 + ((control & 4) ? 4 * (accesses + 2) : 2 * (accesses + 3));
    return (clocks + 3) / 4;
}
}

