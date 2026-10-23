#include "core.hpp"
#include "sound_board.hpp"
#include "captured_counter.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cmath>
void require(bool v,const char *why) {if(!v) throw std::runtime_error(why);}
int main(int argc,char **argv) {
 try {
  if(argc>=4 && std::string(argv[1])=="--pixels") {
   std::ifstream in(argv[2]);std::ofstream out(argv[3]);require(bool(in)&&bool(out),"Cannot open pixel files");
   unsigned variant=argc>4?std::stoul(argv[4]):0;
   sr::CapturedCounter c;c.begin(0,variant);
   std::string row;std::getline(in,row);
   out<<"x,clock,clear,count9,count3,field,end_screen\n";
   while(std::getline(in,row)) {
    std::istringstream columns(row);std::string xtext,htext;
    std::getline(columns,xtext,',');std::getline(columns,htext,',');
    const auto time=std::uint64_t(std::llround(std::stod(htext)*double(sr::CapturedCounter::frame_period)/525+sr::CapturedCounter::frame_period));
    c.advance(time%sr::CapturedCounter::field_period,time/sr::CapturedCounter::field_period);
    out<<xtext<<','<<c.clock_high()<<','<<c.reset_active()<<','<<c.line()<<','<<(c.line()&7)<<','<<c.field_bit()<<','<<c.end_screen()<<'\n';
   }
   return 0;
  }
  require(argc==6,"Usage: rearm_probe ASSETS VARIANT SCENARIO OUTPUT FIELDS; or --pixels INPUT OUTPUT [VARIANT]");
  const unsigned variant=std::stoul(argv[2]);const std::string scenario=argv[3];
  const unsigned fields=std::stoul(argv[5]);require(fields>=9000 && fields<=30000,"Replay field bound");
  require(scenario=="standard" || scenario=="steering" || scenario=="attract" || scenario=="restart" || scenario=="overlays","Unknown replay scenario");
  sr::load(argv[1]);sr::use_field_timing(true,true);sr::use_mame_main_cpu();
  sr::SoundBoard sound(argv[1]);sr::connect_sound(&sound);
  if(variant<sr::CapturedCounter::variants) sr::diagnostic_capture_counter(variant);
  else if(variant==6) sr::diagnostic_shared_model("async-observed-counter-reset");
  else require(variant==7,"Unknown replay variant");
  std::ofstream out(argv[4]);require(bool(out),"Cannot open replay output");
  std::ofstream reads(std::string(argv[4])+".reads.csv");
  reads<<"cycle,address,value,vertical,pc\n";
  sr::observe_timing([&](const char *event,int pc,int address,int value,int vertical) {
   if(std::string(event)=="read" && (address==0xcba0 || address==0xcb90))
    reads<<sr::timing_state().cycles<<','<<address<<','<<value<<','<<vertical<<','<<pc<<'\n';
  });
  out<<"field,frame,step,gate,mode,digit,error,cycles,sound_cycles,samples,blits,halt_cycles,ram_hash,vram_hash,seek\n";
  std::ofstream overlay;
  if(scenario=="overlays") {overlay.open(std::string(argv[4])+".overlay.csv"); overlay<<"field,hash\n";}
  std::vector<int> transitions;int last_digit=-1;std::uint64_t samples=0;
  bool gameplay=false,second_game=false;unsigned holds=0,positive=0,seeks=0,closed_hold=0,longest_closed_hold=0; int previous_frame=-1;
  for(unsigned field=0;field<fields;++field) {
   sr::Input in;
   if(scenario!="attract") {
    in.coin=(field>=5000 && field<5120)||(field>=5500 && field<5620);
    in.start1=field>=6000 && field<6120;
    if(scenario=="restart") {
     in.coin|=(field>=12000 && field<12120)||(field>=12500 && field<12620);
     in.start1|=field>=13000 && field<13120;
    }
    in.up=in.turbo=field>6000;
    if((scenario=="steering" || scenario=="restart") && field>=7000) {
     in.left=(field/600)%2==0;in.right=!in.left;
     in.down=(field%1800)>=1200;in.gear=(field%2400)>=1200;
    }
   }
   auto r=sr::tick(in);const auto t=sr::timing_state();auto audio=sr::take_sound_audio();
   const auto expected=std::uint64_t(field+1)*48000*1001/60000;
   require(r.redraw && t.refreshes==field+1 && audio.size()==expected-samples,"Field/audio cadence");
   samples=expected;
   const auto cycles=(std::uint64_t(field+1)*1000000*1001+59999)/60000;
   require(t.cycles==cycles && sound.stats.cycles==2*t.cycles && t.halt_cycles==0,"Exact concurrent main/sound clocks and unchanged DMA ownership");
   int digit=sr::read_memory(0xaf00);
   if(field>=6000 && field<7000) {
    int wanted=transitions.empty()?4:(transitions.size()==5?255:4-int(transitions.size()));
    if(digit!=last_digit && digit==wanted && transitions.size()<6) transitions.push_back(field);
    last_digit=digit;
   }
   gameplay|=r.frame>3939;
   second_game|=scenario=="restart" && field>13200 && sr::read_memory(0xa10e)==2 && r.frame>3939;
   if(field>=6500 && sr::read_memory(0xa136)==0 && r.frame==previous_frame) ++closed_hold; else closed_hold=0;
   longest_closed_hold=std::max(longest_closed_hold,closed_hold); previous_frame=r.frame;
   if(field>=6500) {holds+=r.step==0;positive+=r.step>0;seeks+=r.seek;}
   // Hash real overlay memory periodically, rather than treating frame numbers
   // as proof of unchanged drawing. No media decode or NVRAM write occurs.
   sr::DiagnosticState d{};if(field%60==0 || field+1==fields) d=sr::diagnostic_state();
   if(overlay.is_open() && field>=5000 && field<=7000 && field%60==0) {
    std::vector<std::uint32_t> background(640*480,0xff282828u),screen;
    sr::composite(screen,background);
    std::uint64_t hash=14695981039346656037ull;
    for(auto pixel:screen) {hash^=pixel;hash*=1099511628211ull;}
    overlay<<field<<','<<hash<<'\n';
    if(field==5520 || field==5760 || field==6000 || field==6120) {
     std::ofstream ppm(std::string(argv[4])+".overlay-"+std::to_string(field)+".ppm",std::ios::binary);
     ppm<<"P6\n640 480\n255\n";
     for(auto pixel:screen) {ppm.put(char(pixel>>16));ppm.put(char(pixel>>8));ppm.put(char(pixel));}
    }
   }
   out<<field<<','<<r.frame<<','<<r.step<<','<<sr::read_memory(0xa136)<<','<<sr::read_memory(0xa10e)<<','<<digit<<','<<sr::read_memory(0xa100)<<','
      <<t.cycles<<','<<sound.stats.cycles<<','<<samples<<','<<t.blits<<','<<t.halt_cycles<<','<<d.ram_hash<<','<<d.vram_hash<<','<<r.seek<<'\n';
  }
  sr::observe_timing({});sr::connect_sound(nullptr);
  std::cout<<"variant="<<variant<<" scenario="<<scenario<<" fields="<<fields<<" samples="<<samples<<" gameplay="<<gameplay<<" held_fields="<<holds<<" moving_fields="<<positive<<" seeks="<<seeks<<" longest_closed_hold="<<longest_closed_hold<<" second_game="<<second_game<<"\nCountdown:";
  for(auto t:transitions) std::cout<<' '<<t;std::cout<<'\n';
  if(scenario!="attract") {
   require(gameplay,"Replay must reach gameplay");require(transitions.size()==6,"Countdown sequence missing");
   for(unsigned n=1;n<6;++n) require(transitions[n]-transitions[n-1]==20,"Countdown cadence differs from 20 fields");
  }
  if(scenario=="restart") require(second_game && longest_closed_hold>=30,"ROM-directed closed hold and second start must both execute");
  return 0;
 } catch(const std::exception &e) {std::cerr<<e.what()<<'\n';return 1;}
}



