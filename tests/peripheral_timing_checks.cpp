#include "../src/shared/peripheral_timing.hpp"
#include "../src/shared/sound_devices.hpp"
#include <iostream>
#include <fstream>
#include <stdexcept>
void require(bool v, const char *why) { if (!v) throw std::runtime_error(why); }
int main(int argc, char **argv) {
    try {
        sr::RasterClock raster;
        sr::Pia6821 pia;
        pia.write(1, 5); // Data register, falling CA1, IRQ enabled.
        bool beyond255 = false;
        unsigned falling = 0, rising = 0;
        for (unsigned n=0; n<1001000; ++n) {
            const auto e = raster.advance(1);
            if (raster.line() == 256) {
                beyond255 = true;
                require(raster.count()==0, "CPU counter must wrap before vertical sync");
            }
            if (e.end_screen_changed) {
                pia.c1(0,raster.end_screen());
                if (!raster.end_screen()) {
                    ++falling;
                    require(raster.line()==256 && pia.irq(0), "End-screen falling edge / IRQ phase");
                    require(pia.read(1)&128, "CA1 flag must survive control reads");
                    pia.read(0);
                    require(!pia.irq(0), "Port A must acknowledge end-screen IRQ");
                } else { ++rising; require(raster.line()==16, "End-screen release phase"); }
            }
        }
        require(beyond255 && falling==60 && rising==60 && raster.fields()==60 && raster.phase()==0,
                "NTSC raster / ninth-bit / 1001ms totals");
        raster.reset();
        raster.diagnostic_phase(1024);
        require(raster.count()==16 && raster.end_screen() && raster.phase()==0 && raster.fields()==0 && raster.field_bit()==0,
                "Diagnostic raster offset must preserve FIELD and wall time");
        raster.diagnostic_phase(-64);
        require(raster.count()==5 && !raster.end_screen() && raster.fields()==0,
                "Negative diagnostic phase wraps within physical field");
        raster.reset();
        constexpr std::uint64_t hour=3600000000ull;
        for (std::uint64_t elapsed=0; elapsed<hour;) {
            const unsigned count=unsigned(std::min<std::uint64_t>(64,hour-elapsed));
            raster.advance(count); elapsed+=count;
        }
        require(raster.fields()==hour*60000/sr::RasterClock::period &&
                raster.phase()==hour*60000%sr::RasterClock::period,
                "Raster clock must not drift over one hour");
        require(raster.field_bit()==(raster.fields()%2)*128,"Independent FIELD polarity");
        // Independent landmarks from Ownby's real-board capture/notes, not
        // countdown output: low-byte rollover, a sustained clear, and line 18.
        raster.reset(); raster.diagnostic_observed();
        std::ofstream waveform;
        if(argc>1) {waveform.open(argv[1]);waveform << "cycle,frame_line,count9,count,field,end_screen,clear,timer,clock\n";}
        bool saw_hold=false,saw_line8=false,saw_line18=false,saw_line525=false;
        unsigned candidate_falls=0,candidate_field_changes=0;
        auto last_field=raster.field_bit();
        for(unsigned t=1;t<=1001000;++t) {
            const auto event=raster.advance(1);
            const auto frame_phase=(raster.fields()&1)*sr::RasterClock::period+raster.phase();
            const unsigned ntsc=unsigned(frame_phase*525/(2*sr::RasterClock::period))+1;
            const auto &state=raster.observed_state();
            if(waveform && t<=33367) waveform<<t<<','<<ntsc<<','<<raster.line()<<','<<raster.count()<<','
                <<raster.field_bit()<<','<<raster.end_screen()<<','<<state.reset_active()<<','<<state.timer_value()<<','<<state.clock_high()<<'\n';
            if(state.reset_active()) {require(raster.count()==0,"Observed clear must hold count zero");saw_hold=true;}
            if(ntsc==8) {require(raster.count()==1,"Capture: count 1 on top-field line 8");saw_line8=true;}
            if(ntsc==18) {require(raster.count()==11,"Notes: count 11 on picture-number line 18");saw_line18=true;}
            if(ntsc==525) {require(raster.count()==255,"Notes: count 255 on line 525");saw_line525=true;}
            if(ntsc==1) require(raster.count()==0,"Low byte must wrap before delayed clear");
            if(event.end_screen_changed && !raster.end_screen()) ++candidate_falls;
            if(raster.field_bit()!=last_field) {++candidate_field_changes;last_field=raster.field_bit();}
        }
        require(saw_hold && saw_line8 && saw_line18 && saw_line525 && candidate_falls==60 && candidate_field_changes==60,
                "Observed two-field waveform landmarks and edge totals");
        require(raster.fields()==60 && raster.phase()==0,"Candidate must preserve exact physical clock");
        require(sr::blitter_halt_cycles(0,2,3)==9 && sr::blitter_halt_cycles(4,2,3)==15,
                "SC1 fast/slow transfer and acquisition clocks");
        require(sr::blitter_halt_cycles(0,0,0)==4 && sr::blitter_halt_cycles(4,0,0)==5,
                "SC2 zero dimensions represent one byte");
        require(sr::blitter_halt_cycles(0,255,255)==65028 &&
                sr::blitter_halt_cycles(4,255,255)==130053,"Full-size DMA duration overflow");
        std::cout << "Raster edges, PIA acknowledgement, hour clock and SC1 durations passed\n";
        return 0;
    } catch(const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
