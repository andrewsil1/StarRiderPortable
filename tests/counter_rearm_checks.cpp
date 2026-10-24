#include "../src/shared/observed_counter.hpp"
#include <iostream>
#include <stdexcept>
void require(bool value, const char *message) { if(!value) throw std::runtime_error(message); }
using Chain=sr::CounterRearmChain;
void tick(Chain &c, bool clear=false) {
    c.drive({false,false,clear}); c.drive({true,false,clear}); c.drive({false,false,clear});
}
void stop(Chain &c, bool clear=false) {
    for(unsigned n=0;n<228;++n) tick(c,clear);
    require(c.timer_value()==228 && c.terminal_count() && !c.increment_high(),"228 terminal stop");
}
int main() {
    try {
        Chain c; c.begin();
        for(unsigned n=0;n<256;++n)
            require(Chain::terminal_decode(n)==(n>=228 && (n%8)>=4),"Four-bit terminal decode truth table");
        for(unsigned n=1;n<=228;++n) {
            auto edge=c.drive({true,false,false});
            require(edge.timer_rise && !edge.increment_rise && c.line()==256,"Timer edge must not increment vertical count");
            require(c.timer_value()==n && c.terminal_count()==(n==228),"First terminal assertion");
            require(edge.terminal_changed==(n==228),"Terminal transition reported once");
            c.drive({true,false,false});
            require(c.timer_value()==n,"Held timer clock is not another edge");
            c.drive({false,false,false});
        }
        for(unsigned n=0;n<512;++n) tick(c);
        require(c.timer_value()==228 && c.line()==256,"Stopped timer must not wrap or clock vertical");
        auto rearm=c.drive({false,true,false});
        require(rearm.increment_rise && rearm.terminal_changed && rearm.timer_clear_changed && c.line()==257,"Clear of stopped timer raises vertical clock");
        for(unsigned n=0;n<8;++n) c.drive({bool(n&1),true,false});
        require(c.timer_value()==0 && c.line()==257,"Held clear suppresses timer and repeated increments");
        auto release=c.drive({false,false,false});
        require(!release.increment_rise && c.line()==257,"Clear release is not another increment");
        tick(c); c.drive({false,true,false});
        require(c.line()==257,"Early rearm without terminal cannot increment vertical");
        c.drive({true,false,false}); // genuine low-to-high clock after clear
        require(c.timer_value()==1,"Clear release with new clock edge counts once");
        c.drive({true,true,false}); c.drive({true,false,false});
        require(c.timer_value()==0,"Release clear with clock already high cannot count");
        c.drive({false,false,false});
        // Exhaust all retained vertical states: low-byte and ninth-bit wrap,
        // plus asynchronous clear priority on an increment edge.
        for(unsigned initial=0;initial<512;++initial) {
            c.begin(initial); stop(c);
            auto e=c.drive({false,true,false});
            require(e.increment_rise && c.line()==((initial+1)&511),"Nine-bit rising-edge count and rollover");
            c.begin(initial); stop(c);
            e=c.drive({false,true,true});
            require(e.increment_rise && c.line()==0 && !c.end_screen(),"Async vertical clear wins over simultaneous edge");
            c.drive({false,false,true}); stop(c,true);
            c.drive({false,true,true});
            require(c.line()==0,"Vertical clear holds through rearm");
            e=c.drive({false,false,false});
            require(!e.increment_rise && c.line()==0,"No deferred edge on vertical clear release");
        }
        c.begin(15); stop(c); c.drive({false,true,false});
        require(c.line()==16 && c.end_screen(),"Blank latch sets at 16");
        c.drive({false,false,false}); stop(c); c.drive({false,true,false});
        require(c.line()==17 && c.end_screen(),"Blank latch retains set state");
        c.drive({false,false,true});
        require(c.line()==0 && !c.end_screen(),"Async clear resets decoder-driven blank latch without clock");
        // Distinct rearm timings must remain distinguishable even without a
        // physical-line transition. These are stimulus cases, not board variants.
        Chain early,late; early.begin(7); late.begin(7); stop(early); stop(late);
        early.drive({false,true,false});
        require(early.line()==8 && late.line()==7,"Rearm event is independent of physical line grid");
        late.drive({false,true,false});
        require(late.line()==8,"Delayed rearm moves vertical edge");
        std::cout<<"Counter terminal decode, clock edges, rearm, clear priority, all 512 vertical states and blank latch passed\n";
        return 0;
    } catch(const std::exception &e) { std::cerr<<e.what()<<'\n'; return 1; }
}
