#include "pia_fifo.hpp"
#include "emu.h"
#include "6821pia.h"
#include "2812fifo.h"
#include <algorithm>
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
    }
}
int main() {
    try {
        pia_cases(); pia_reference(); fifo_cases(); fifo_reference();
        std::cout << "PIA/FIFO handshake, IRQ/reset/high-Z/input-ready cases and 160000 raw-source adapter operations passed\n";
    } catch(const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
