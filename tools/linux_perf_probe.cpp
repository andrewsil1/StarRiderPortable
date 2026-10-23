#include "core.hpp"
#include "frontend.hpp"
#include "media.hpp"
#include "sdl_host.hpp"
#include "sound_board.hpp"
#include "timing.hpp"
#include <csignal>
#include <dlfcn.h>
#include <fstream>
#include <iostream>
#include <sys/syscall.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

// External timing of unchanged production libraries. No diagnostic core,
// state restoration, RAM edits, NVRAM writes or hardware-codec substitution.
namespace {
using Clock=std::chrono::steady_clock;
volatile std::sig_atomic_t interrupted=0;
void interrupt(int) {interrupted=1;}
double ms(Clock::time_point a,Clock::time_point b) {return std::chrono::duration<double,std::milli>(b-a).count();}
double cpu_ms() {timespec t{};clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return t.tv_sec*1000.+t.tv_nsec/1.e6;}
constexpr unsigned slots=524288;
volatile std::sig_atomic_t histogram[slots]{},outside=0;
std::uintptr_t image_base=0;
void anchor() {}
void sample(int,siginfo_t*,void* context) {
    const auto* state=static_cast<ucontext_t*>(context);
#if defined(__aarch64__)
    const std::uintptr_t pc=state->uc_mcontext.pc;
#elif defined(__x86_64__)
    const std::uintptr_t pc=state->uc_mcontext.gregs[REG_RIP];
#else
#error Unsupported sampler architecture
#endif
    const auto slot=(pc-image_base)/4;
    if(pc>=image_base && slot<slots)histogram[slot]=histogram[slot]+1;
    else outside=outside+1;
}
struct Sampler {
    timer_t timer{};bool active=false;
    void start() {
        Dl_info info{};if(!dladdr(reinterpret_cast<void*>(&anchor),&info))throw std::runtime_error("Locate sampling image");
        image_base=reinterpret_cast<std::uintptr_t>(info.dli_fbase);
        struct sigaction action{};action.sa_sigaction=sample;action.sa_flags=SA_SIGINFO;sigemptyset(&action.sa_mask);
        if(sigaction(SIGPROF,&action,nullptr))throw std::runtime_error("Install sampler");
        sigevent event{};event.sigev_notify=SIGEV_THREAD_ID;event.sigev_signo=SIGPROF;event._sigev_un._tid=int(syscall(SYS_gettid));
        if(timer_create(CLOCK_THREAD_CPUTIME_ID,&event,&timer))throw std::runtime_error("Create thread CPU sampler");
        active=true;itimerspec period{};period.it_value.tv_nsec=period.it_interval.tv_nsec=2000000;
        if(timer_settime(timer,0,&period,nullptr))throw std::runtime_error("Start CPU sampler");
    }
    void stop() {
        if(!active)return;
        sigset_t mask;sigemptyset(&mask);sigaddset(&mask,SIGPROF);sigprocmask(SIG_BLOCK,&mask,nullptr);
        timer_delete(timer);active=false;
    }
    ~Sampler(){stop();}
};
struct Row {unsigned field;int mode,heat,frame,step;double core,cpu,wait,transform,composite,bezel,audio,present,work,late;};
sr::Input input(const std::vector<unsigned char>& bytes,unsigned field) {
    const unsigned mask=bytes[field*2]|(unsigned(bytes[field*2+1])<<8);
    return {bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),bool(mask&32),
        bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
}
}
int main(int argc,char** argv) {
    try {
        if(argc<7 || argc>8)throw std::runtime_error("Usage: probe ASSETS INPUTS FIRST COUNT PREFIX headless|present|coverage [sample]");
        const auto assets=std::filesystem::path(argv[1]);const unsigned first=std::stoul(argv[3]),count=std::stoul(argv[4]);
        const std::string prefix=argv[5],mode=argv[6];const bool coverage=mode=="coverage",present=mode=="present" || coverage,sampling=argc==8;
        if((mode!="headless" && !present) || (sampling && std::string(argv[7])!="sample"))throw std::runtime_error("Invalid probe mode");
        std::ifstream fixture(argv[2],std::ios::binary);const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(fixture),{}};
        if(!count || bytes.size()%2 || std::uint64_t(first)+count>bytes.size()/2)throw std::runtime_error("Fixture/range mismatch");
        sr::load(assets);sr::use_disc_sync_timing();sr::load_disc_data(assets/"video/StarRider_H264.mp4");
        sr::SoundBoard sound(assets);sr::connect_sound(&sound);
        struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
        std::signal(SIGINT,interrupt);std::signal(SIGTERM,interrupt);
        sr::linux_host::Options options;options.video_driver="wayland";options.renderer="opengles2";
        options.audio_driver="dummy";options.fullscreen="desktop";options.vsync=false;
        std::unique_ptr<sr::linux_host::Session> session;std::unique_ptr<sr::linux_host::Video> video;
        std::unique_ptr<Media> media;std::vector<std::uint32_t> bezel,pixels,output;
        std::shared_ptr<const std::vector<std::uint32_t>> display_bezel;
        sr::DisplayLayers layers;
        sr::FieldRenderer renderer;sr::FrameCadence cadence(true);sr::linux_host::Waiter waiter;
        Clock::time_point deadline,measured_begin;Sampler sampler;
        std::vector<Row> rows;rows.reserve(first+count);
        std::ofstream checkpoints(prefix+".checkpoints.csv");if(!checkpoints)throw std::runtime_error("Cannot write checkpoints");
        std::uint64_t samples=0;double interval_core=0;
        for(unsigned field=0;field<first+count && !interrupted;++field) {
            if(field==first) {
                if(present) {session=std::make_unique<sr::linux_host::Session>(options);video=std::make_unique<sr::linux_host::Video>(options);SDL_SetWindowTitle(video->window(),"Star Rider performance replay");}
                media=std::make_unique<Media>(assets/"video/StarRider_H264.mp4",present ? sr::linux_host::make_sdl_audio(options) : std::unique_ptr<sr::host::AudioOutput>{});
                bezel=sr::linux_host::load_bezel(assets/"frontal/frontal.bmp");
                display_bezel=std::make_shared<const std::vector<std::uint32_t>>(bezel);
                deadline=measured_begin=Clock::now();if(sampling)sampler.start();
                std::cout<<"MEASUREMENT begin="<<first<<" count="<<count<<" mode="<<mode<<" diagnostics="<<SR_DIAGNOSTICS<<std::endl;
            }
            if(video) {SDL_Event event;while(SDL_PollEvent(&event))if(event.type==SDL_QUIT || (event.type==SDL_KEYDOWN && event.key.keysym.scancode==SDL_SCANCODE_ESCAPE))interrupted=1;}
            const auto began=Clock::now();const double cpu_begin=cpu_ms();
            const auto request=sr::tick(input(bytes,field));const double cpu_done=cpu_ms();const auto core_done=Clock::now();
            if(!request.redraw)throw std::runtime_error("Missing physical field");
            auto wait_done=core_done,transform_done=core_done,composite_done=core_done,bezel_done=core_done;
            if(media) {
                if(renderer.needs_background(request)) {
                    const auto& decoded=media->frame(request.frame);wait_done=Clock::now();
                    renderer.background(decoded,request);transform_done=Clock::now();
                }
                if(request.step)media->prefetch_frame(request.frame+request.step);
                if(coverage)layers={renderer.background_pixels(),sr::capture_overlay(),display_bezel,false};
                else sr::composite(pixels,renderer.background_pixels()); // Installed inclusive-overlap baseline.
                composite_done=Clock::now();
                if(!coverage)sr::FieldRenderer::cabinet(pixels,bezel,false,output);bezel_done=Clock::now();
            }
            const auto effects=sr::take_sound_audio();samples+=effects.size();
            if(media)media->audio(request.frame,request.step,present,effects,{true,request.transport_enabled,request.seek,unsigned(effects.size())});
            const auto audio_done=Clock::now();
            if(video){if(coverage)video->present_layers_at(layers,deadline,field);else video->present_at(output,deadline,field);}
            const auto ready=Clock::now();
            if(media)deadline+=cadence.next();
            rows.push_back({field,sr::read_memory(0xa10e),sr::read_memory(0xa1e9),request.frame,request.step,
                ms(began,core_done),cpu_done-cpu_begin,ms(core_done,wait_done),ms(wait_done,transform_done),ms(transform_done,composite_done),
                ms(composite_done,bezel_done),ms(bezel_done,audio_done),ms(audio_done,ready),ms(began,ready),media ? std::max(0.,ms(deadline,ready)) : 0});
            interval_core+=ms(began,core_done);
            if((field+1)%500==0) {
                auto hash=[](std::uint64_t& h,std::uint32_t word){for(unsigned shift=0;shift<32;shift+=8){h^=(word>>shift)&255;h*=1099511628211ull;}};
                std::uint64_t ram=14695981039346656037ull,image=ram;
                for(int address=0xa000;address<0xc000;++address)hash(ram,sr::read_memory(address));
                std::vector<std::uint32_t> check,black(640*480,0xff000000u);sr::composite(check,black);for(auto pixel:check)hash(image,pixel);
                checkpoints<<field+1<<','<<request.frame<<','<<request.step<<','<<request.displacement<<','<<request.expanded<<','<<sr::program_counter()<<','<<ram<<','<<image<<','<<samples<<'\n';checkpoints.flush();
                std::cout<<"progress="<<field+1<<" mode="<<rows.back().mode<<" core_mean_ms="<<interval_core/500<<std::endl;interval_core=0;
            }
            if(media && present) {if(ready-deadline>std::chrono::milliseconds(250))deadline=ready;waiter.until(deadline);}
        }
        sampler.stop();const auto finished=Clock::now();if(media)media->drain();
        std::ofstream csv(prefix+".csv");if(!csv)throw std::runtime_error("Cannot write timings");
        csv<<"field,mode,heat,frame,step,core_ms,core_cpu_ms,video_wait_ms,transform_ms,composite_ms,bezel_ms,audio_ms,present_ms,work_ms,lateness_ms\n";
        for(const auto& r:rows)csv<<r.field<<','<<r.mode<<','<<r.heat<<','<<r.frame<<','<<r.step<<','<<r.core<<','<<r.cpu<<','<<r.wait<<','<<r.transform<<','<<r.composite<<','<<r.bezel<<','<<r.audio<<','<<r.present<<','<<r.work<<','<<r.late<<'\n';
        if(!csv || !checkpoints)throw std::runtime_error("Cannot finish probe logs");
        if(sampling) {std::ofstream profile(prefix+".profile.csv");profile<<"relative_pc,samples\n";for(unsigned i=0;i<slots;++i)if(histogram[i])profile<<std::hex<<i*4<<std::dec<<','<<histogram[i]<<'\n';profile<<"outside,"<<outside<<'\n';}
        std::cout<<"complete fields="<<rows.size()<<" measured_wall_ms="<<(media ? ms(measured_begin,finished) : 0)<<" samples="<<samples<<" sound_cycles="<<sound.cycles()<<std::endl;
        return interrupted ? 2 : 0;
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
