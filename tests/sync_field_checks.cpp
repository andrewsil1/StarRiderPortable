#include "core.hpp"
#include "synthetic_disc_sync.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
void require(bool v,const char* why){if(!v)throw std::runtime_error(why);}
int main(int argc,char**argv){try{
 require(argc>1,"Assets required");
 std::array<std::uint8_t,32> prom{};std::ifstream f(std::filesystem::path(argv[1])/"roms/u114.82s123",std::ios::binary);
 f.read(reinterpret_cast<char*>(prom.data()),32);require(f.gcount()==32,"PROM required");
 std::ofstream trace;if(argc>2){trace.open(argv[2]);trace<<"wiring,width,phase,tick,h_n,q117,request,clear_n,stop,inhibit,e,q,prom,cpu_edge\n";}
 // Independent rate check: exactly 525 ordinary pulse assertions in
 // two NTSC fields, including fractional tick positions at line boundaries.
 sr::SyntheticDiscSync ordinary;ordinary.vertical=false;
 unsigned pulses=0;bool previous=true;
 for(unsigned tick=0;tick<800800;++tick){
  bool level=ordinary(tick);pulses+=previous&&!level;previous=level;
  require(level==ordinary(tick+800800),"Two-field waveform periodicity");
 }
 require(pulses==525,"Exactly 525 lines per two fields");
 unsigned cases=0;
 for(auto wiring:{sr::VggSyncInputs::Wiring::Printed,sr::VggSyncInputs::Wiring::PhotographedRework})
 for(bool loss:{false,true}) for(unsigned width:{24u,56u,112u,168u,224u})for(unsigned phase=0;phase<24;++phase){
  sr::SyntheticDiscSync wave;wave.width=width;wave.phase=phase;wave.loss=loss;
  sr::MasterScheduler c;c.sync_inputs(prom,wiring,wave);
  bool reacquired=false;
  unsigned held=0,current=0,longest=0;std::map<unsigned,unsigned> lengths;
  while(c.ticks()<1201200){auto step=c.next();auto state=c.sync_state();
   if(c.ticks()>800800 && c.inhibited())reacquired=true;
   if(c.inhibited()){++held;++current;}else if(current){++lengths[current];longest=std::max(longest,current);current=0;}
   if(loss && c.ticks()>400400 && c.ticks()<800800)require(!c.inhibited(),"Missing sync must release inhibit");
   if(trace.is_open()&&loss&&phase==0&&width==112 && (c.ticks()<30000 || (c.ticks()>399000&&c.ticks()<402000)|| (c.ticks()>799000&&c.ticks()<802000)))
    trace<<int(wiring)<<','<<width<<','<<phase<<','<<c.ticks()<<','<<state.h_n<<','<<state.q117<<','<<state.request<<','<<state.clear_n<<','<<state.stop<<','<<c.inhibited()<<','<<c.e()<<','<<state.q<<','<<unsigned(c.outputs())<<','<<step.cpu_edge<<'\n';
  }
  require(reacquired,"Sync must qualify inhibit again in the third field");
  require(held>0 && c.cpu_edges()>0 && longest>0,"Exercise holds, release, reacquisition and CPU opportunities");
  if(phase==0)std::cout<<"loss="<<loss<<" wiring="<<int(wiring)<<" width="<<width<<" held_ticks="<<held<<" max_hold="<<longest<<" edges="<<c.cpu_edges()<<" hold_histogram=";
  if(phase==0){for(auto [length,count]:lengths)std::cout<<length<<':'<<count<<';';std::cout<<'\n';}
  ++cases;
 }
 std::cout<<"PASS "<<cases<<" complete three-field cases (continuous sync and middle-field loss), both wiring variants, five widths, all 24 phases\n";
 return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
