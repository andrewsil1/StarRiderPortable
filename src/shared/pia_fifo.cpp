#include "pia_fifo.hpp"
#include "emu.h"
#include "6821pia.h"
#include "2812fifo.h"
namespace sr {
struct Pia6821::Impl:pia6821_device {
    Pia6821 &owner;
    unsigned pullups=255;
    unsigned ddra=0;
    bool cb2_pullup=true;
    bool input_b_explicit=false;
    explicit Impl(const machine_config &config,Pia6821 &p):pia6821_device(config,"pia",nullptr),owner(p) {
        writepa_handler().set([this](offs_t,u8 value,u8 mask) { publish(0,value,mask); });
        writepb_handler().set([this](offs_t,u8 value,u8 mask) { publish(1,value,mask); });
        tspb_handler().set([this] { return u8(pullups); });
        ca2_handler().set([this](int value) { if(owner.c2_output) owner.c2_output(0,value!=0); });
        cb2_handler().set([this](int) { if(owner.c2_output) owner.c2_output(1,resolved_cb2()); });
        irqa_handler().set([this](int value) { owner.irq_level[0]=value!=0; if(owner.irq_output) owner.irq_output(0,value!=0); });
        irqb_handler().set([this](int value) { owner.irq_level[1]=value!=0; if(owner.irq_output) owner.irq_output(1,value!=0); });
        device_start(); device_reset();
        // Star Rider's unconnected data inputs are pulled high. Control input
        // levels are kept distinct from output latch state, as MAME models them.
        porta_w(255); portb_w(255);
    }
    void publish(int n,unsigned value,unsigned mask) {
        if(n==0) mask=ddra;
        if(owner.port_drive) owner.port_drive(n,value,mask);
        if(owner.port) owner.port(n,value);
    }
    bool resolved_cb2() { return cb2_output_z()?cb2_pullup:cb2_output(); }
    void reset_device() { ddra=0; device_reset(); }
};
Pia6821::Pia6821() { static const machine_config config; impl=std::make_unique<Impl>(config,*this); }
Pia6821::~Pia6821()=default;
void Pia6821::checkpoint(StateArchive& a) {impl->checkpoint(a);a(irq_level,impl->pullups,impl->ddra,impl->cb2_pullup,impl->input_b_explicit);}
void Pia6821::reset() { impl->reset_device(); }
unsigned Pia6821::read(int r) { return impl->read(r&3); }
unsigned Pia6821::peek(int r) const {
    auto &machine=impl->machine();
    struct Guard { bool &value; bool old; Guard(bool &v):value(v),old(v){v=true;} ~Guard(){value=old;} } guard(machine.suppress_side_effects);
    return impl->read(r&3);
}
void Pia6821::write(int r,unsigned v) {
    r&=3;
    if(r==0 && !(peek(1)&4)) impl->ddra=v&255;
    impl->write(r,u8(v));
}
void Pia6821::set_input(int n,unsigned v) {
    if(n==0) impl->porta_w(u8(v));
    else { impl->input_b_explicit=true; impl->portb_w(u8(v)); }
}
void Pia6821::set_b_pullups(unsigned v) {
    impl->pullups=v&255;
    if(!impl->input_b_explicit) impl->portb_w(u8(v));
    impl->publish(1,impl->b_output(),unsigned(~impl->port_b_z_mask())&255);
}
void Pia6821::set_cb2_pullup(bool v) {
    impl->cb2_pullup=v;
    if(impl->cb2_output_z() && c2_output) c2_output(1,v);
}
unsigned Pia6821::pins(int n) const { return n==0?impl->a_output():impl->b_output(); }
void Pia6821::c1(int n,bool v) { if(n==0) impl->ca1_w(v); else impl->cb1_w(v); }
void Pia6821::c2(int n,bool v) { if(n==0) impl->ca2_w(v); else impl->cb2_w(v); }
bool Pia6821::c2_pin(int n) const { return n==0?impl->ca2_output_z():impl->resolved_cb2(); }
bool Pia6821::c2_high_z(int n) const { return !(peek(n*2+1)&32); }

struct Fifo2812::Impl:fifo2812_device {
    unsigned occupancy=0;
    bool mr=true,pl=false,pd=false,half=false;
    explicit Impl(const machine_config &config):fifo2812_device(config,"fifo",nullptr) {
        flag_cb().set([this](int v){half=v!=0;});
        device_resolve_objects(); device_start(); device_reset();
    }
};
Fifo2812::Fifo2812() { static const machine_config config; impl=std::make_unique<Impl>(config); }
Fifo2812::~Fifo2812()=default;
void Fifo2812::checkpoint(StateArchive& a) {impl->checkpoint(a);a(impl->occupancy,impl->mr,impl->pl,impl->pd,impl->half);}
void Fifo2812::reset() { reset_pin(false); reset_pin(true); }
unsigned Fifo2812::count() const { return impl->occupancy; }
unsigned Fifo2812::output() const { return impl->q_r(); }
bool Fifo2812::valid() const { return impl->or_r()!=0; }
bool Fifo2812::full() const { return count()==32; }
bool Fifo2812::input_busy() const { return impl->ir_r()!=0; }
bool Fifo2812::flag() const { return impl->half; }
void Fifo2812::data_pin(unsigned v) { impl->d_w(u8(v)); }
void Fifo2812::load_pin(bool v) {
    if(v!=impl->pl && v && impl->mr && !input_busy()) ++impl->occupancy;
    impl->pl=v; impl->pl_w(v);
}
void Fifo2812::pop_pin(bool v) {
    if(v!=impl->pd && v && impl->mr && valid()) --impl->occupancy;
    impl->pd=v; impl->pd_w(v);
}
void Fifo2812::reset_pin(bool high) {
    if(!high && impl->mr) impl->occupancy=0;
    impl->mr=high; impl->mr_w(high);
}
void Fifo2812::output_enable(bool high) { impl->oe_w(high); }
void Fifo2812::load(unsigned v) {
    if(input_busy() || impl->pl) throw std::runtime_error("2812 load without input-ready/PL release");
    data_pin(v); load_pin(true); load_pin(false);
}
void Fifo2812::strobe() { pop_pin(!impl->pd); pop_pin(!impl->pd); }
} // namespace sr
