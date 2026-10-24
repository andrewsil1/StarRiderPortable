#include "../src/shared/captured_counter.hpp"
#include "../src/shared/peripheral_timing.hpp"
#include <iostream>
#include <stdexcept>
void check(bool v,const char *why) {if(!v) throw std::runtime_error(why);}
int main() {
 try {
  for(unsigned variant=0;variant<sr::CapturedCounter::variants;++variant) {
   for(unsigned offset:{12345u,20000u}) {
    sr::RasterClock switched;
    for(unsigned n=0;n<offset;++n)switched.advance(1);
    switched.select_capture(variant);
    switched.advance(0); // A no-op must not mark a newly selected model settled.
    sr::CapturedCounter reference;reference.begin(unsigned((switched.fields()&1)*128),variant);
    for(unsigned n=0;n<64;++n) {
     switched.advance_master_ticks(1);reference.advance(switched.phase(),switched.fields());
     check(switched.line()==reference.line() && switched.field_bit()==reference.field_bit() &&
      switched.end_screen()==reference.end_screen() && switched.capture_state().clock_high()==reference.clock_high() &&
      switched.capture_state().reset_active()==reference.reset_active(),"Capture selection mid-field must catch up on first advance");
    }
   }
   sr::RasterClock batched,single;batched.select_capture(variant);single.select_capture(variant);
   sr::CapturedCounter per_tick;per_tick.begin(0,variant);
   for(unsigned elapsed=0;elapsed<2402400;) {
    check(batched.service_ticks()==std::min(unsigned((sr::RasterClock::period-batched.phase()+2499)/2500),
     per_tick.ticks_until_event(batched.phase(),batched.fields())),"Cached service horizon differs from original calculation");
    const auto ticks=std::min({batched.service_ticks(),12u,2402400-elapsed});
    const auto event=batched.advance_master_ticks(ticks);
    bool field=false,end=false;
    for(unsigned n=0;n<ticks;++n) {
     const auto one=single.advance_master_ticks(1);
     per_tick.advance(single.phase(),single.fields());
     check(single.line()==per_tick.line() && single.field_bit()==per_tick.field_bit() &&
      single.end_screen()==per_tick.end_screen() && single.capture_state().clock_high()==per_tick.clock_high() &&
      single.capture_state().reset_active()==per_tick.reset_active(),"Cached raster differs from per-tick pin replay");
     check(n+1==ticks || (!one.field_reset && !one.end_screen_changed),"Batch crossed an observable raster edge");
     field|=one.field_reset;end|=one.end_screen_changed;
    }
    check(event.field_reset==field && event.end_screen_changed==end && batched.phase()==single.phase() &&
     batched.fields()==single.fields() && batched.line()==single.line() && batched.field_bit()==single.field_bit() &&
     batched.capture_state().clock_high()==single.capture_state().clock_high() &&
     batched.capture_state().reset_active()==single.capture_state().reset_active(),"Batched raster differs from single tick reference");
    elapsed+=ticks;
   }
   sr::CapturedCounter reference; reference.begin(0,variant,0);
   const auto settled=sr::capture_data::clear_end+sr::CapturedCounter::h(2);
   reference.advance(settled,0);
   for(unsigned seed=0;seed<512;++seed) {
    sr::CapturedCounter c; c.begin(0,variant,seed); c.advance(settled,0);
    check(c.line()==reference.line() && c.end_screen()==reference.end_screen(),"Clear must erase every nine-bit initial state");
   }
   sr::RasterClock clock; clock.select_capture(variant);
   // Power-on latch state is not measured. Count periodic edges only after
   // one complete frame has exercised both decoder latch controls.
   clock.advance(33367);
   const auto initial_fields=clock.fields(), initial_phase=clock.phase();
   unsigned falls=0,field_changes=0; bool last_blank=clock.end_screen(); unsigned last_field=clock.field_bit();
   bool checked525=false;
   for(unsigned e=0;e<1001000;++e) {
    clock.advance(1);
    const auto &c=clock.capture_state();
    if(c.reset_active()) check(c.line()==0,"Counter must stay zero throughout clear");
    if(c.end_screen()!=last_blank) {if(!c.end_screen()) ++falls;last_blank=c.end_screen();}
    if(c.field_bit()!=last_field) {++field_changes;last_field=c.field_bit();}
    const auto p=(clock.fields()&1)*sr::CapturedCounter::field_period+clock.phase();
    if(p>=sr::CapturedCounter::h(524)+sr::CapturedCounter::h(1)/2 &&
       p<sr::CapturedCounter::h(524)+sr::CapturedCounter::h(1)/2+60000) {
       check((c.line()&255)==(variant==sr::CapturedCounter::rejected_bottom_early_half?0:255),"Independent line-525 landmark discriminates bottom-field hypothesis");
       checked525=true;
    }
   }
   check(checked525 && field_changes==60 && falls==60,"Two-field edge totals");
   check(clock.fields()==initial_fields+60 && clock.phase()==initial_phase,"Capture model must preserve exact physical time");
  }
  sr::VerticalCounterPins pins;
  for(unsigned seed=0;seed<512;++seed) {
   pins.begin(seed,false); pins.drive(true,true); check(pins.line()==0,"Async clear priority");
   pins.drive(true,false); check(pins.line()==0,"No deferred edge on release");
   pins.drive(false,false); pins.drive(true,false);check(pins.line()==1,"First new edge after release");
  }
  std::cout<<"Capture counter: six hypotheses, all 512 initial states, 60-field clock/clear/latch checks; wrong bottom half-line rejected by line 525\n";
  return 0;
 } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}

