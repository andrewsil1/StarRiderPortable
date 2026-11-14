#include "mame6809.hpp"
#include "mame6809_grouped.hpp"
#include <algorithm>
#include <array>
#include <iostream>
#include <stdexcept>
#include <vector>
using Cpu=sr::mame::Cpu;
void check(bool value,const char *message) { if(!value) throw std::runtime_error(message); }
struct Event { uint64_t cycle; bool write; uint16_t address; uint8_t data; int access;
    bool operator==(const Event &) const=default; };
template<class CpuType> struct BasicBus {
    CpuType cpu;
    std::array<uint8_t,65536> memory{};
    std::vector<Event> events;
    uint64_t ticks=0;
    BasicBus() {
        cpu.read=[&](uint16_t a,typename CpuType::Access access) {
            events.push_back({cpu.cycles(),false,a,memory[a],int(access)}); return memory[a];
        };
        cpu.write=[&](uint16_t a,uint8_t v) {
            events.push_back({cpu.cycles(),true,a,v,int(CpuType::Access::Data)}); memory[a]=v;
        };
        cpu.cycle=[&]{++ticks;};
    }
    unsigned finish(unsigned limit=1000) {
        unsigned charge=0;
        do { charge+=cpu.resume(1); if(charge>limit) throw std::runtime_error("CPU did not reach boundary"); }
        while(!cpu.at_boundary());
        check(cpu.cycles()==ticks,"cycle callbacks must match charged E cycles");
        return charge;
    }
    void load(std::initializer_list<uint8_t> code) {
        memory.fill(0); std::copy(code.begin(),code.end(),memory.begin()+0x1000);
        memory[0xfffe]=0x10; cpu.reset(); finish();
        events.clear(); check(cpu.registers().pc==0x1000,"reset vector");
    }
};
using Bus=BasicBus<Cpu>;
void corrected_cases() {
    for(auto prefix: {0,0x10,0x11}) {
        Bus b; b.load({0x10,0xce,0x90,0,0x3f}); check(b.finish()==4,"LDS cycles");
        if(prefix) { b.memory[0x1004]=uint8_t(prefix); b.memory[0x1005]=0x3f; }
        const int vector=prefix==0x10?0xfff4:prefix==0x11?0xfff2:0xfffa;
        b.memory[vector]=0x20;
        check(b.finish()==unsigned(prefix?20:19),"SWI family cycle total");
        check(b.cpu.registers().pc==0x2000 && b.cpu.registers().s==0x8ff4,"SWI stack/vector");
    }
    Bus b; b.load({0x10,0xce,0x90,0,0xce,0x12,0x34,0x11,0xbc,0x20,0});
    b.memory[0x2000]=0x90; b.finish(); b.finish(); b.finish();
    check(b.cpu.registers().cc&4,"CMPS extended compares S");
    Bus stack; stack.load({0x10,0xce,0x90,0,0x34,0x80}); stack.finish(); stack.events.clear(); stack.finish();
    std::vector<uint16_t> writes;
    for(auto &e:stack.events) if(e.write) writes.push_back(e.address);
    check(writes==std::vector<uint16_t>{0x8fff,0x8ffe},"PSHS PC low-byte-first bus order");
}
void undefined_prefixes() {
    // Immediate LDA exists on page 1 only. In either prefixed form, the
    // fetched opcode is reused; the following byte is its operand.
    for(uint8_t prefix : {0x10,0x11}) {
        Bus bounded;
        BasicBus<sr::mame_grouped::Cpu> grouped;
        const auto code={prefix,uint8_t(0x86),uint8_t(0x42),uint8_t(0x12)};
        bounded.load(code); grouped.load(code);
        const auto start=bounded.cpu.cycles();
        do {
            check(bounded.cpu.resume(1)<=1,"Prefixed instruction must yield at each E cycle");
        } while(!bounded.cpu.at_boundary());
        check(bounded.cpu.cycles()-start==3,"Prefix adds one cycle to immediate LDA");
        check(bounded.cpu.registers().a==0x42 && bounded.cpu.registers().pc==0x1003,
              "Undefined page opcode executes as page 1");
        const std::vector<Event> expected={
            {start+1,false,0x1000,prefix,int(Cpu::Access::Opcode)},
            {start+2,false,0x1001,0x86,int(Cpu::Access::Opcode)},
            {start+3,false,0x1002,0x42,int(Cpu::Access::Argument)}
        };
        check(bounded.events==expected,"Undefined page opcode must not fetch an extra opcode");
        check(grouped.finish()==3 && grouped.events==expected,"Grouped prefix bus trace");
        check(bounded.finish()==2 && bounded.cpu.registers().pc==0x1004,
              "Execution continues at the next instruction after a prefix");
    }
}
void interrupts() {
    Bus b; b.load({0x12,0x10,0xce,0x90,0,0x12,0x1c,0xaf,0x12});
    b.memory[0xfffc]=0x20; b.memory[0x2000]=0x3b;
    b.cpu.set_line(Cpu::Line::Nmi,true);
    check(b.finish()==2 && b.cpu.registers().pc==0x1001,"early NMI is inhibited");
    b.finish(); // LDS qualifies future edges, not the already asserted level.
    check(b.finish()==2 && b.cpu.registers().pc==0x1006,"NMI held across LDS does not invent edge");
    b.cpu.set_line(Cpu::Line::Nmi,false); b.cpu.set_line(Cpu::Line::Nmi,true);
    check(b.finish()==19 && b.cpu.registers().pc==0x2000,"qualified NMI edge");
    b.finish(); check(b.cpu.registers().pc==0x1006,"NMI RTI");
    b.finish(); // ANDCC enables IRQ and FIRQ.
    b.memory[0xfff6]=0x21; b.memory[0x2100]=0x3b;
    b.memory[0xfff8]=0x22; b.memory[0x2200]=0x3b;
    b.cpu.set_line(Cpu::Line::Irq,true); b.cpu.set_line(Cpu::Line::Firq,true);
    check(b.finish()==10 && b.cpu.registers().pc==0x2100,"FIRQ priority");
    check(b.finish()==6,"short FIRQ RTI");
    check(b.finish()==10 && b.cpu.registers().pc==0x2100,"held FIRQ retriggers");
    b.cpu.set_line(Cpu::Line::Firq,false); b.finish();
    check(b.finish()==19 && b.cpu.registers().pc==0x2200,"pending IRQ is preserved");
}
void chunking_and_instances() {
    Bus a,b;
    auto program={uint8_t(0x86),uint8_t(0x12),uint8_t(0x8b),uint8_t(0x34),uint8_t(0xb7),uint8_t(0x30),uint8_t(0),uint8_t(0x20),uint8_t(0xfe)};
    // Same reset and program, then drive one instance in single-cycle budgets.
    a.load(program); b.load(program);
    auto start=a.cpu.cycles();
    auto count=b.cpu.run(200);
    while(a.cpu.cycles()-start<count) a.cpu.run(1);
    check(a.cpu.registers()==b.cpu.registers(),"chunked register equivalence");
    check(a.events==b.events && a.memory==b.memory,"chunked bus equivalence");
    check(a.cpu.cycles()==b.cpu.cycles(),"actual charged cycles agree");
    check(a.memory[0x3000]==0x46,"independent instance arithmetic/store");
}
void waits_and_bus_phase() {
    Bus sync; sync.load({0x13,0x12});
    sync.cpu.run(20);
    check(sync.cpu.registers().pc==0x1001 && !sync.cpu.at_boundary(),"SYNC suspends fetch");
    sync.cpu.set_line(Cpu::Line::Irq,true); // Masked, but releases SYNC.
    sync.finish();
    check(sync.cpu.registers().pc==0x1001,"masked IRQ wakes SYNC without vector");
    check(sync.finish()==2 && sync.cpu.registers().pc==0x1002,"instruction after SYNC");
    Bus cwai; cwai.load({0x10,0xce,0x90,0,0x3c,0xef,0x12});
    cwai.memory[0xfff8]=0x20; cwai.memory[0x2000]=0x3b; cwai.finish();
    cwai.cpu.run(30);
    check(cwai.cpu.registers().s==0x8ff4 && cwai.cpu.registers().pc==0x1006,"CWAI full stack and wait");
    auto s=cwai.cpu.registers().s;
    cwai.cpu.set_line(Cpu::Line::Irq,true); cwai.finish();
    check(cwai.cpu.registers().pc==0x2000 && cwai.cpu.registers().s==s,"CWAI wake does not restack");
    cwai.cpu.set_line(Cpu::Line::Irq,false); cwai.finish();
    check(cwai.cpu.registers().pc==0x1006 && cwai.cpu.registers().s==0x9000,"CWAI RTI");
    Bus phase; phase.load({0xb6,0x20,0});
    const auto start=phase.cpu.cycles();
    phase.cpu.cycle=[&] { ++phase.ticks; if(phase.cpu.cycles()-start==5) phase.memory[0x2000]=0x5a; };
    check(phase.finish()==5 && phase.cpu.registers().a==0x5a,"extended LDA samples after final-cycle hook");
    check(phase.events.back().address==0x2000 && phase.events.back().cycle==start+5,"LDA data bus phase");
}
void exhaustive_byte_arithmetic() {
    // Independent arithmetic oracle; no expected results come from the old CPU.
    Bus b;
    for (auto opcode:{0x8b,0x89,0x80,0x82}) {
        const bool subtraction=opcode==0x80 || opcode==0x82;
        const bool with_carry=opcode==0x89 || opcode==0x82;
        for(int carry=0;carry<(with_carry?2:1);++carry)
        for(int a=0;a<256;++a) for(int v=0;v<256;++v) {
            b.memory[0xfffe]=0x10;
            const uint8_t code[]={0x1c,0,0x1a,uint8_t(carry),0x86,uint8_t(a),uint8_t(opcode),uint8_t(v)};
            std::copy(std::begin(code),std::end(code),b.memory.begin()+0x1000);
            b.cpu.reset(); b.finish(); b.events.clear();
            for(int i=0;i<4;++i) b.finish();
            int full=subtraction?a-v-carry:a+v+carry;
            auto result=uint8_t(full);
            const bool overflow=subtraction?bool((a^v)&(a^result)&128):bool((~(a^v))&(a^result)&128);
            unsigned flags=(result==0?4:0)|(result&128?8:0)|(full<0 || full>255?1:0)|(overflow?2:0);
            unsigned mask=15;
            if(!subtraction) { mask|=32; if((a&15)+(v&15)+carry>15) flags|=32; }
            const auto actual=b.cpu.registers();
            check(actual.a==result && (actual.cc&mask)==flags,"byte arithmetic result/flags");
            b.events.clear();
        }
    }
}
void split_dummy_reference() {
    Bus bounded;
    BasicBus<sr::mame_grouped::Cpu> grouped;
    const auto program={uint8_t(0x10),uint8_t(0xce),uint8_t(0x90),uint8_t(0), // LDS
        uint8_t(0x8e),uint8_t(0x20),uint8_t(0), // LDX
        uint8_t(0x86),uint8_t(0x12),uint8_t(0xc6),uint8_t(3),uint8_t(0x3d), // MUL
        uint8_t(0xa6),uint8_t(0x89),uint8_t(0),uint8_t(1), // LDA 16-bit offset,X
        uint8_t(0x34),uint8_t(0x7f),uint8_t(0x35),uint8_t(0x7f), // PSHS/PULS
        uint8_t(0xbd),uint8_t(0x11),uint8_t(0),uint8_t(0x20),uint8_t(0xe7)};
    bounded.load(program); grouped.load(program);
    for(auto *memory:{&bounded.memory,&grouped.memory}) {
        (*memory)[0x2001]=0x67; (*memory)[0x1100]=0x86; (*memory)[0x1101]=0x45; (*memory)[0x1102]=0x39;
    }
    for(int i=0;i<300;++i) {
        auto start=bounded.cpu.cycles();
        do { check(bounded.cpu.resume(1)<=1,"split backend must honor one-cycle boundary"); }
        while(!bounded.cpu.at_boundary());
        auto charge=grouped.finish();
        check(bounded.cpu.cycles()-start==charge,"split/grouped instruction charge");
        auto a=bounded.cpu.registers(); auto b=grouped.cpu.registers();
        check(a.pc==b.pc && a.s==b.s && a.u==b.u && a.x==b.x && a.y==b.y && a.a==b.a && a.b==b.b && a.dp==b.dp && a.cc==b.cc,"split/grouped register state");
        check(bounded.events==grouped.events && bounded.memory==grouped.memory,"split/grouped bus trace");
        bounded.events.clear(); grouped.events.clear();
    }
}
void scoped_execution() {
    Bus ordinary,scoped;
    for(auto* b:{&ordinary,&scoped}) {
        b->load({0x10,0xce,0x90,0,0x1c,0,0x86,0x25,0x97,0x20,0x8b,1,0x20,0xf8});
        b->memory[0xfff8]=0x20;b->memory[0x2000]=0x3b;
    }
    {
        Cpu::Execution execution(scoped.cpu);
        for(unsigned n=0;n<2000;++n) {
            const bool irq=n>=300 && n<320;
            ordinary.cpu.set_line(Cpu::Line::Irq,irq);scoped.cpu.set_line(Cpu::Line::Irq,irq);
            check(execution.resume()==ordinary.cpu.resume(1),"Scoped dispatch cycle charge");
            check(scoped.cpu.registers()==ordinary.cpu.registers() && scoped.cpu.cycles()==ordinary.cpu.cycles(),"Scoped dispatch registers/cycles");
            check(scoped.events==ordinary.events && scoped.memory==ordinary.memory,"Scoped dispatch complete bus trace/memory");
        }
        bool rejected=false;
        try { scoped.cpu.resume(1); } catch(const std::logic_error&) {rejected=true;}
        check(rejected,"Scoped execution must reject nested normal execution");
        rejected=false;
        try { Cpu::Execution nested(scoped.cpu); } catch(const std::logic_error&) {rejected=true;}
        check(rejected,"Scoped execution must reject a nested scope");
        rejected=false;
        try { scoped.cpu.reset(); } catch(const std::logic_error&) {rejected=true;}
        check(rejected,"Scoped execution must reject reset");
    }
    scoped.cpu.reset();scoped.finish();
    bool threw=false;
    scoped.cpu.cycle=[] {throw std::runtime_error("Injected cycle callback failure");};
    try { Cpu::Execution execution(scoped.cpu);for(unsigned n=0;n<100;++n)execution.resume(); }
    catch(const std::runtime_error&) {threw=true;}
    check(threw,"Scoped callback failure must propagate");
    scoped.cpu.cycle={};scoped.cpu.reset();scoped.cpu.resume(1);
    Cpu unbound;bool rejected=false;
    try { Cpu::Execution execution(unbound); } catch(const std::logic_error&) {rejected=true;}
    check(rejected,"Scoped execution must validate bus bindings");
}
int main() {
    try {
        corrected_cases(); undefined_prefixes(); interrupts(); chunking_and_instances(); waits_and_bus_phase(); exhaustive_byte_arithmetic(); split_dummy_reference(); scoped_execution();
        std::cout << "MAME MC6809E SWI/CMPS, undefined prefixes, stack bus order, NMI/FIRQ/IRQ, waits, bus phase, chunked execution, grouped-reference comparison and 393216 arithmetic cases passed\n";
    } catch(const std::exception &e) { std::cerr << e.what() << '\n'; return 1; }
}
