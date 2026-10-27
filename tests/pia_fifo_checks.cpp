#include "pia_fifo.hpp"
#include "emu.h"
#include "6821pia.h"
#include "2812fifo.h"
#include <algorithm>
#include <deque>
#include <iostream>
#include <tuple>
#include <vector>
void check(bool ok,const char *message) { if(!ok) throw std::runtime_error(message); }
struct RawPia:pia6821_device {
    explicit RawPia(const machine_config &c):pia6821_device(c,"ref",nullptr) {
        device_start(); device_reset(); porta_w(255); portb_w(255);
        tspb_handler().set([]{return u8(255);});
    }
    void reset() { device_reset(); }
    unsigned peek(unsigned reg) {
        machine().suppress_side_effects=true;
        auto result=read(reg); machine().suppress_side_effects=false; return result;
    }
};
struct RawFifo:fifo2812_device {
    bool half=false;
    explicit RawFifo(const machine_config &c):fifo2812_device(c,"ref",nullptr) {
        flag_cb().set([this](int v){half=v!=0;});
        device_resolve_objects(); device_start(); device_reset();
    }
};
unsigned random(unsigned &state) { state^=state<<13; state^=state>>17; state^=state<<5; return state; }
void pia_cases() {
    sr::Pia6821 a,b;
    a.write(1,0x26); a.read(0); check(!a.c2_pin(0),"CA2 read handshake begins");
    a.c1(0,false); a.c1(0,true); check(a.c2_pin(0),"CA1 directly restores CA2");
    b.write(3,0x26); b.write(2,0x55); check(!b.c2_pin(1),"CB2 write handshake begins");
    b.c1(1,false); b.c1(1,true);
    check(!b.c2_pin(1) && (b.peek(3)&128),"CB1 latches flag without premature CB2 restore");
    b.peek(2); check(!b.c2_pin(1),"debugger peek does not acknowledge handshake");
    b.read(2); check(b.c2_pin(1) && !(b.peek(3)&128),"port-B read acknowledges/restores CB2");
    a.read(0); // Clear the earlier CA1 handshake flag before testing CA2 alone.
    a.write(1,0x1f); a.c2(0,false); a.c2(0,true);
    check(a.irq(0) && (a.peek(1)&64),"C2 rising flag and enabled IRQ");
    a.write(1,0x17); check(!a.irq(0) && (a.peek(1)&64),"disable IRQ preserves pending flag");
    a.write(1,0x1f); check(a.irq(0),"reenable observes latched IRQ");
    std::vector<std::pair<int,bool>> irqs;
    unsigned reset_mask=255;
    a.irq_output=[&](int n,bool v){check(a.irq(n)==v,"IRQ callback reads the newly published level"); irqs.emplace_back(n,v);};
    a.port_drive=[&](int n,unsigned,unsigned mask){if(n==0) reset_mask=mask;};
    a.reset();
    check(irqs==std::vector<std::pair<int,bool>>{{0,false},{1,false}} && reset_mask==0,"reset propagates IRQ clear and input drive mask");
    check(a.c2_pin(0) && a.c2_high_z(0),"CA2 reset resolves internal pullup");
    b.reset(); b.set_cb2_pullup(false);
    check(b.c2_high_z(1) && !b.c2_pin(1),"CB2 input follows explicit board pull-down");
    b.write(3,0x3c); check(!b.c2_high_z(1) && b.c2_pin(1),"CB2 driven high overrides pull-down");
    b.write(3,0); check(b.c2_high_z(1) && !b.c2_pin(1),"CB2 release restores board pull-down");
    b.set_b_pullups(0xa5); b.write(2,0xf0); b.write(3,4); b.write(2,0x5a);
    check(b.pins(1)==0x55 && b.read(2)==0x55,"mixed DDR resolves high-Z port B using board pullups");
    b.set_input(1,0x09); check(b.read(2)==0x59,"external input drives input-selected bits");
}
void pia_reference() {
    machine_config config; RawPia raw(config); sr::Pia6821 dut;
    using Event=std::tuple<char,int,unsigned,unsigned>;
    std::vector<Event> actual,expected;
    unsigned ddra=0;
    dut.port_drive=[&](int n,unsigned v,unsigned mask){actual.emplace_back('P',n,v,mask);};
    dut.c2_output=[&](int n,bool v){actual.emplace_back('C',n,v,0);};
    dut.irq_output=[&](int n,bool v){check(dut.irq(n)==v,"IRQ reference callback reads new level"); actual.emplace_back('I',n,v,0);};
    raw.writepa_handler().set([&](offs_t,u8 v,u8){expected.emplace_back('P',0,v,ddra);});
    raw.writepb_handler().set([&](offs_t,u8 v,u8 mask){expected.emplace_back('P',1,v,mask);});
    raw.ca2_handler().set([&](int v){expected.emplace_back('C',0,bool(v),0);});
    raw.cb2_handler().set([&](int){expected.emplace_back('C',1,raw.cb2_output_z()?true:raw.cb2_output(),0);});
    raw.irqa_handler().set([&](int v){expected.emplace_back('I',0,bool(v),0);});
    raw.irqb_handler().set([&](int v){expected.emplace_back('I',1,bool(v),0);});
    unsigned rng=0x68212812;
    for(unsigned i=0;i<60000;++i) {
        auto word=random(rng),op=word%8,n=(word>>8)&1,value=(word>>16)&255,reg=(word>>12)&3;
        switch(op) {
        case 0:
            if(reg==0 && !(raw.peek(1)&4)) ddra=value;
            dut.write(reg,value); raw.write(reg,u8(value)); break;
        case 1: check(dut.read(reg)==raw.read(reg),"PIA reference register read"); break;
        case 2: dut.c1(n,value&1); if(n) raw.cb1_w(value&1); else raw.ca1_w(value&1); break;
        case 3: dut.c2(n,value&1); if(n) raw.cb2_w(value&1); else raw.ca2_w(value&1); break;
        case 4: dut.set_input(n,value); if(n) raw.portb_w(u8(value)); else raw.porta_w(u8(value)); break;
        case 5: ddra=0; dut.reset(); raw.reset(); break;
        default: check(dut.peek(reg)==raw.peek(reg),"PIA reference non-acknowledging peek"); break;
        }
        check(actual==expected,"PIA raw-source callback sequence and drive masks");
        actual.clear(); expected.clear();
        for(unsigned r=0;r<4;++r) check(dut.peek(r)==raw.peek(r),"PIA reference register state");
        check(dut.irq(0)==bool(raw.irq_a_state()) && dut.irq(1)==bool(raw.irq_b_state()),"PIA reference IRQ state");
    }
}
void fifo_cases() {
    sr::Fifo2812 f;
    f.pop_pin(true);
    f.load(200); // First arrival is consumed by the already-high dump.
    for(unsigned i=0;i<31;++i) f.load(i+1);
    check(f.count()==31 && !f.full() && f.input_busy() && !f.valid(),"PD-high input busy at 31 occupied registers");
    bool rejected=false; try { f.load(99); } catch(const std::runtime_error &) { rejected=true; }
    check(rejected,"board adapter refuses an un-stretched busy load");
    f.pop_pin(false);
    check(!f.input_busy() && f.valid() && f.output()==1,"PD falling ripples into output and releases input");
    f.load(32); f.pop_pin(true);
    check(f.input_busy() && f.count()==31 && f.output()==1,"full pipeline retains busy input after output pop");
    f.pop_pin(false); check(!f.input_busy() && f.output()==2,"falling edge ripples full pipeline");
    f.reset(); check(f.count()==0 && !f.flag() && !f.valid() && f.output()==0,"FIFO reset propagates empty data/flags");
    f.load(0x5a); f.output_enable(false); check(f.output()==255,"OE disabled is high impedance");
    f.output_enable(true); check(f.output()==0x5a,"OE reenable restores retained data");
}
void fifo_reference() {
    machine_config config; RawFifo raw(config); sr::Fifo2812 dut;
    unsigned rng=0x28126821;
    for(unsigned i=0;i<100000;++i) {
        auto word=random(rng); bool v=(word>>8)&1;
        switch(word%6) {
        case 0: dut.data_pin(word>>16); raw.d_w(u8(word>>16)); break;
        case 1: dut.load_pin(v); raw.pl_w(v); break;
        case 2: dut.pop_pin(v); raw.pd_w(v); break;
        case 3: dut.reset_pin(v); raw.mr_w(v); break;
        case 4: dut.output_enable(v); raw.oe_w(v); break;
        case 5: dut.reset(); raw.mr_w(0); raw.mr_w(1); break;
        }
        check(dut.output()==raw.q_r() && dut.valid()==bool(raw.or_r()) && dut.input_busy()==bool(raw.ir_r()) && dut.flag()==raw.half,"FIFO raw-source data/ready/half-full state");
        check(dut.count()<=32 && dut.flag()==(dut.count()>=15),"FIFO occupancy/flag consistency");
        check(dut.count()==raw.count_r(),"wrapper count matches device after every pin event");
    }
}
void fifo_busy_rejection() {
    // Synthetic sequence: exercise both a full FIFO and PD-held input blockage.
    for(bool hold_output:{false,true}) {
        sr::Fifo2812 f;
        const unsigned capacity=hold_output?31:32;
        f.pop_pin(hold_output);
        if(hold_output) f.load(200); // Consume the first arrival, then block refill.
        for(unsigned i=0;i<capacity;++i) f.load(i);
        check(f.input_busy() && f.count()==capacity && f.flag(),"synthetic fill blocks input");
        for(unsigned value:{165U,90U,255U}) {
            f.data_pin(value); f.load_pin(true);
            check(f.input_busy() && f.count()==capacity && f.flag() && f.valid()==!hold_output,
                  "busy PL edge preserves occupancy and flags");
            f.load_pin(false);
        }
        sr::StateArchive save; f.checkpoint(save); auto bytes=save.take();
        // Restore into a previously used instance, including shadow count and pin levels.
        sr::Fifo2812 restored; restored.load(200);
        sr::StateArchive load{std::span<const unsigned char>(bytes)};
        restored.checkpoint(load); load.finish();
        for(auto *fifo:{&f,&restored}) {
            check(fifo->input_busy() && fifo->count()==capacity && fifo->flag(),"busy checkpoint flags/count");
            if(hold_output) fifo->pop_pin(false);
            for(unsigned i=0;i<capacity;++i) {
                check(fifo->valid() && fifo->output()==i && fifo->count()==capacity-i,
                      "busy commands preserve every queued byte in order");
                fifo->strobe();
                check(fifo->flag()==(fifo->count()>=15),"drain preserves half-full flag");
            }
            check(!fifo->valid() && !fifo->input_busy() && !fifo->count() && !fifo->flag(),"ordered drain empties FIFO");
            fifo->load(73);
            check(fifo->valid() && fifo->output()==73 && fifo->count()==1,"subsequent ready load accepted");
            fifo->reset();
            check(!fifo->valid() && !fifo->input_busy() && !fifo->count() && !fifo->flag() && !fifo->output(),"reset clears rejected-load state");
        }
    }
}
void fifo_held_load_and_reset_release() {
    sr::Fifo2812 f;
    for(unsigned i=0;i<32;++i) f.load(i);
    f.data_pin(201); f.load_pin(true); // Rejected while the input is occupied.
    f.strobe();
    check(f.count()==31 && f.input_busy() && f.output()==1,"held PL keeps original input busy after drain opens space");
    f.data_pin(202); f.load_pin(true);
    check(f.count()==31 && f.input_busy(),"held PL and data changes do not reload input");
    f.load_pin(false);
    check(!f.input_busy() && f.count()==31,"PL release permits original input to ripple");
    for(unsigned i=1;i<32;++i) {
        check(f.valid() && f.output()==i,"held PL preserves original queue"); f.strobe();
    }
    check(!f.count() && !f.valid(),"held PL adds no deferred command");

    // Exercise both PL levels at reset release, with each PD level preserved.
    for(bool pl:{false,true}) for(bool pd:{false,true}) {
        sr::Fifo2812 original;
        original.load(19); original.pop_pin(pd); original.load_pin(pl);
        original.reset_pin(false);
        original.data_pin(61); original.load_pin(!pl); original.load_pin(pl);
        check(!original.count() && !original.input_busy() && !original.valid() && !original.output(),"MR low suppresses input loading");
        // Save during reset; release must behave identically after restoration.
        sr::StateArchive save; original.checkpoint(save); auto bytes=save.take();
        sr::Fifo2812 restored;
        sr::StateArchive load{std::span<const unsigned char>(bytes)};
        restored.checkpoint(load); load.finish();
        for(auto *fifo:{&original,&restored}) {
            fifo->data_pin(87); fifo->reset_pin(true);
            check(fifo->count()==unsigned(pl) && fifo->input_busy()==pl && !fifo->valid() && !fifo->flag(),"MR release loads exactly once iff PL high");
            fifo->data_pin(94); fifo->reset_pin(true); fifo->load_pin(pl);
            check(fifo->count()==unsigned(pl),"unchanged MR and PL do not retrigger");
            if(pl) fifo->load_pin(false);
            else fifo->load(87);
            if(pd) {
                check(!fifo->valid() && !fifo->count() && fifo->output()==87,"held PD consumes reset-release arrival");
                fifo->load(87); // This second word waits behind the consumed word.
            }
            fifo->pop_pin(false);
            check(fifo->valid() && fifo->output()==87 && fifo->count()==1,"reset release captures current data and preserves PD");
            fifo->strobe();
            check(!fifo->count() && !fifo->valid() && !fifo->input_busy(),"reset-release word drains once");
            fifo->load(103);
            check(fifo->valid() && fifo->output()==103 && fifo->count()==1,"normal load works after reset-release word");
        }
    }
}
void fifo_output_controls() {
    machine_config config; RawFifo raw(config);
    std::vector<unsigned> ready;
    raw.or_cb().set([&](int v){ready.push_back(unsigned(v));});
    raw.pd_w(1); raw.write(41);
    check(raw.q_r()==41 && !raw.or_r() && raw.count_r()==0 && ready==std::vector<unsigned>{1,0},"PD-high first arrival pulses ready then is consumed");
    raw.write(42); raw.write(43);
    check(raw.q_r()==41 && !raw.or_r() && raw.count_r()==2,"PD-high later arrivals retain first output");
    sr::StateArchive save; raw.checkpoint(save); auto bytes=save.take();
    RawFifo restored(config); sr::StateArchive load{std::span<const unsigned char>(bytes)};
    restored.checkpoint(load); load.finish();
    for(auto *f:{&raw,&restored}) {
        f->pd_w(0);
        check(f->or_r() && f->q_r()==42 && f->count_r()==2,"PD release advances after checkpoint");
        f->pd_w(1); f->pd_w(0);
        check(f->q_r()==43 && f->count_r()==1,"PD release preserves queued order");
        f->pd_w(1); f->mr_w(0); f->mr_w(1); f->write(44);
        check(!f->or_r() && !f->count_r() && f->q_r()==44,"reset clears consumed-output state with PD preserved high");
    }
    sr::Fifo2812 f;
    f.load(11); f.output_enable(false);
    for(unsigned i=0;i<5;++i) f.strobe();
    f.load(12);
    check(f.count()==2 && f.valid() && f.output()==255,"OE-low ignores dump pulses and accepts input");
    f.output_enable(true);
    check(f.output()==11 && f.count()==2,"OE restores original undumped output");
    f.strobe(); check(f.output()==12 && f.count()==1,"enabled dump resumes in order");
    f.reset(); f.output_enable(false); f.pop_pin(true); f.load(51);
    check(f.valid() && f.count()==1,"disabled dump does not consume first arrival");
    f.pop_pin(false); f.output_enable(true);
    check(f.output()==51 && f.count()==1,"inhibited held dump preserves first arrival");
    f.reset();
    for(unsigned i=0;i<32;++i) f.load(i);
    f.output_enable(false);
    sr::StateArchive disabled_save; f.checkpoint(disabled_save); auto disabled_bytes=disabled_save.take();
    sr::Fifo2812 disabled_restore;
    sr::StateArchive disabled_load{std::span<const unsigned char>(disabled_bytes)};
    disabled_restore.checkpoint(disabled_load); disabled_load.finish();
    for(auto *fifo:{&f,&disabled_restore}) {
        for(unsigned i=0;i<20;++i) fifo->strobe();
        check(fifo->count()==32 && fifo->full() && fifo->flag() && fifo->valid(),"OE-low checkpoint preserves full count and flags across dumps");
        fifo->output_enable(true);
        for(unsigned i=0;i<32;++i) {
            check(fifo->valid() && fifo->output()==i,"OE-inhibited full queue drains in order"); fifo->strobe();
        }
        check(!fifo->count() && !fifo->flag() && !fifo->valid(),"enabled drain empties restored OE-inhibited queue");
    }
}
void fifo_overlapping_output_controls() {
    // A falling dump input must never overwrite an occupied output register,
    // including when the rising edge was inhibited by OE.
    for(unsigned size:{2U,15U,32U}) {
        sr::Fifo2812 original;
        for(unsigned i=0;i<size;++i) original.load(i+31);
        original.output_enable(false); original.pop_pin(true);
        sr::StateArchive save; original.checkpoint(save); auto bytes=save.take();
        sr::Fifo2812 restored;
        sr::StateArchive load{std::span<const unsigned char>(bytes)};
        restored.checkpoint(load); load.finish();
        for(auto *fifo:{&original,&restored}) {
            fifo->output_enable(true);
            // Do not turn the model's OE-edge choice into a hardware assertion.
            const bool occupied=fifo->valid();
            const unsigned word=fifo->output(),count=fifo->count();
            fifo->pop_pin(false);
            if(occupied) check(fifo->valid() && fifo->output()==word && fifo->count()==count,
                               "overlapping inhibited dump cannot overwrite occupied output");
            // With this model's unchanged OE-edge policy, every input survives.
            check(fifo->count()==size,"overlap conserves modeled occupancy");
            for(unsigned i=0;i<size;++i) {
                check(fifo->valid() && fifo->output()==i+31 && fifo->count()==size-i,
                      "overlap preserves complete synthetic queue");
                fifo->strobe();
                check(fifo->flag()==(fifo->count()>=15),"overlap drain preserves flag/count");
            }
            check(!fifo->count() && !fifo->valid(),"overlap drain empties queue");
            fifo->reset(); fifo->load(97);
            check(fifo->count()==1 && fifo->valid() && fifo->output()==97,"normal load after overlap reset");
        }
    }
    machine_config config; RawFifo raw(config);
    raw.write(61); raw.write(62);
    std::vector<unsigned> ready;
    raw.or_cb().set([&](int value){ready.push_back(unsigned(value));});
    raw.oe_w(0); raw.pd_w(1); raw.oe_w(1);
    ready.clear(); raw.pd_w(0);
    check(ready.empty() && raw.q_r()==61 && raw.count_r()==2,
          "inhibited dump release does not publish a spurious ready transition");
}
void fifo_overlap_reset_recovery() {
    // MR overrides output control. Check recovery without asserting an
    // undocumented word-consumption policy for the preceding OE/PD overlap.
    for(unsigned sequence=0;sequence<4;++sequence) {
        sr::Fifo2812 original;
        original.load(17); original.load(18);
        if(sequence==0 || sequence==2) {
            original.output_enable(false); original.pop_pin(true);
            if(sequence==2) original.output_enable(true);
        } else {
            original.pop_pin(true); original.output_enable(false);
            if(sequence==3) original.pop_pin(false);
        }
        sr::StateArchive save; original.checkpoint(save); auto bytes=save.take();
        sr::Fifo2812 restored;
        sr::StateArchive load{std::span<const unsigned char>(bytes)};
        restored.checkpoint(load); load.finish();
        for(auto *fifo:{&original,&restored}) {
            fifo->reset_pin(false);
            check(!fifo->count() && !fifo->valid() && !fifo->flag() && !fifo->input_busy(),
                  "MR clears state after either OE/PD edge ordering");
            fifo->output_enable(true);
            check(fifo->output()==0,"OE exposes reset output after overlap");
            fifo->pop_pin(false); fifo->reset_pin(true);
            fifo->load(71); fifo->load(72);
            check(fifo->count()==2 && fifo->valid() && fifo->output()==71,"fresh load after overlap reset");
            fifo->strobe();
            check(fifo->count()==1 && fifo->valid() && fifo->output()==72,"fresh dump after overlap reset");
            fifo->strobe();
            check(!fifo->count() && !fifo->valid(),"no stale overlap command after reset");
        }
    }
}
void fifo_synthetic_queue_model() {
    // Independent behavioral oracle for settled parallel pulses. OE only
    // changes with PD low, avoiding the undocumented overlap policy.
    sr::Fifo2812 f;
    std::deque<unsigned> expected;
    bool enabled=true;
    unsigned rng=0x4d3928;
    for(unsigned i=0;i<20000;++i) {
        const auto word=random(rng);
        switch(word%7) {
        case 0: case 1: case 2:
            if(expected.size()<32) { f.load((word>>16)&255); expected.push_back((word>>16)&255); }
            else {
                f.data_pin(word>>16); f.load_pin(true); f.load_pin(false);
            }
            break;
        case 3: case 4:
            f.strobe(); if(enabled && !expected.empty()) expected.pop_front(); break;
        case 5: enabled=!enabled; f.output_enable(enabled); break;
        case 6:
            if((word>>8)%16==0) { f.reset(); expected.clear(); }
            break;
        }
        check(f.count()==expected.size() && f.valid()==!expected.empty() && f.flag()==(expected.size()>=15),
              "independent synthetic queue count/ready/flag");
        if(enabled && !expected.empty()) check(f.output()==expected.front(),"independent synthetic queue data order");
        if(!enabled) check(f.output()==255,"independent synthetic queue OE high impedance");
        if(i%113==0) {
            sr::StateArchive save; f.checkpoint(save); auto bytes=save.take();
            // Disturb state before restoring into the same device.
            f.reset(); f.output_enable(!enabled);
            sr::StateArchive load{std::span<const unsigned char>(bytes)};
            f.checkpoint(load); load.finish();
            check(f.count()==expected.size() && f.valid()==!expected.empty() && f.flag()==(expected.size()>=15),
                  "independent queue checkpoint flags/count");
            check(!enabled?f.output()==255:expected.empty() || f.output()==expected.front(),
                  "independent queue checkpoint output");
        }
    }
    f.output_enable(true);
    while(!expected.empty()) {
        check(f.valid() && f.output()==expected.front(),"independent queue final ordered drain");
        f.strobe(); expected.pop_front();
    }
    check(!f.count() && !f.valid() && !f.flag(),"independent queue final empty");
}
int main() {
    try {
        pia_cases(); pia_reference(); fifo_cases(); fifo_busy_rejection(); fifo_held_load_and_reset_release(); fifo_output_controls(); fifo_overlapping_output_controls(); fifo_overlap_reset_recovery(); fifo_synthetic_queue_model(); fifo_reference();
        std::cout << "PIA/FIFO handshake, IRQ/reset/high-Z/input-ready cases and 160000 raw-source adapter operations passed\n";
    } catch(const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
