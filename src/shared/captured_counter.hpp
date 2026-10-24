#pragma once
#include "state_archive.hpp"
#include "counter_capture_data.hpp"
#include "vertical_counter.hpp"
#include <algorithm>
#include <cstdint>
#include <stdexcept>
#include <vector>
namespace sr {
// Capture-constrained effective counter clock/reset. It deliberately does not
// invent the unobserved timer-clear/RC/clock-inhibit circuitry. Measured top-field
// pin transitions are replayed; ordinary lines and the bottom field are explicit
// extrapolations tested by the acceptance harness, not measured board variants.
class CapturedCounter {
public:
    static constexpr std::uint64_t field_period=1001000000ull;
    static constexpr std::uint64_t frame_period=2*field_period;
    enum Variant : unsigned { center, early, late, bottom_early_quarter,
                              bottom_late_half, rejected_bottom_early_half, variants };
    struct Event { std::uint64_t time; bool is_clear, high; };
private:
    std::vector<Event> events;
    VerticalCounterPins vertical;
    std::uint64_t previous=0;
    unsigned field=0;
    std::size_t cursor=0;
    void apply(const Event &e) {
        if(e.is_clear) {
            if(e.high && !vertical.reset_active()) field^=128;
            vertical.drive(vertical.clock_high(),e.high);
        } else vertical.drive(e.high,vertical.reset_active());
    }
public:
    void checkpoint(StateArchive& a) {a(vertical,previous,field,cursor);if(cursor>events.size())throw std::runtime_error("Counter checkpoint cursor");}
    static constexpr std::uint64_t h(unsigned n) { return std::uint64_t(n)*frame_period/525; }
    void begin(unsigned field_bit=0, unsigned variant=center, unsigned initial_count=255) {
        if(variant>=variants) throw std::invalid_argument("Unknown capture-counter bound");
        events.clear(); cursor=0; field=field_bit;
        previous=(field_bit?field_period:0);
        const std::int64_t shift=variant==early?-std::int64_t(capture_data::uncertainty):
                                 variant==late?std::int64_t(capture_data::uncertainty):0;
        auto add=[&](std::int64_t time, bool is_clear, bool high) {
            time=(time%std::int64_t(frame_period)+frame_period)%frame_period;
            events.push_back({std::uint64_t(time),is_clear,high});
        };
        // A full-line clock grid continues across the half-line field boundary.
        // The measured top-field segment replaces, rather than supplements, it.
        for(unsigned line=0;line<525;++line) {
            if(line>=13) add(std::int64_t(h(line))+shift,false,true);
            const auto fall=h(line+1)-capture_data::low_width;
            if(fall>=h(13)) add(std::int64_t(fall)+shift,false,false);
        }
        for(auto e:capture_data::top_edges) add(std::int64_t(e.phase)+shift,false,e.high);
        for(unsigned parity=0;parity<2;++parity) {
            std::int64_t bottom=0;
            if(parity && variant==bottom_early_quarter) bottom=-std::int64_t(h(1)/4);
            if(parity && variant==bottom_late_half) bottom=std::int64_t(h(1)/2);
            if(parity && variant==rejected_bottom_early_half) bottom=-std::int64_t(h(1)/2);
            add(std::int64_t(parity*field_period+capture_data::clear_start)+shift+bottom,true,true);
            add(std::int64_t(parity*field_period+capture_data::clear_end)+shift+bottom,true,false);
        }
        std::sort(events.begin(),events.end(),[](const auto &a,const auto &b) {
            if(a.time!=b.time) return a.time<b.time;
            // Assert clear before a coincident clock; release after it. Real
            // recovery/removal behavior is not established by the image.
            const auto rank=[](const auto &e) {return e.is_clear?(e.high?0:2):1;};
            return rank(a)<rank(b);
        });
        bool initial_clock=false;
        for(const auto &e:events) if(e.time<previous && !e.is_clear) initial_clock=e.high;
        vertical.begin(initial_count,initial_clock);
        while(cursor<events.size() && events[cursor].time<previous) ++cursor;
    }
    void advance(std::uint64_t phase,std::uint64_t fields) {
        const auto current=(fields&1)*field_period+phase;
        if(current<previous) {
            while(cursor<events.size()) apply(events[cursor++]);
            cursor=0;
        }
        while(cursor<events.size() && events[cursor].time<=current) apply(events[cursor++]);
        previous=current;
    }
    unsigned line() const {return vertical.line();}
    unsigned field_bit() const {return field;}
    bool end_screen() const {return vertical.end_screen();}
    bool reset_active() const {return vertical.reset_active();}
    bool clock_high() const {return vertical.clock_high();}
    const std::vector<Event> &schedule() const {return events;}
    unsigned ticks_until_event(std::uint64_t phase,std::uint64_t fields) const {
        const auto now=(fields&1)*field_period+phase;
        const auto next=cursor<events.size()?events[cursor].time:frame_period+events.front().time;
        return unsigned(std::max<std::uint64_t>(1,(next-now+2499)/2500));
    }
};
}
