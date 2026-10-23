#include "field_pipeline.hpp"
#include "frontend.hpp"
#include "media.hpp"
#include "sdl_host.hpp"
#include "sound_board.hpp"
#include "timing.hpp"
#include <bit>
#include <csignal>
#include <atomic>
#include <fstream>
#include <iostream>
#include <sstream>
#include <time.h>

namespace {
using Clock=std::chrono::steady_clock;
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted=false;
void interrupt(int){interrupted.store(true,std::memory_order_relaxed);}
double ms(Clock::time_point a,Clock::time_point b){return std::chrono::duration<double,std::milli>(b-a).count();}
double cpu_ms(){timespec t{};clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t);return t.tv_sec*1000.+t.tv_nsec/1.e6;}
void hash(std::uint64_t& h,std::uint32_t word){for(unsigned shift=0;shift<32;shift+=8){h^=(word>>shift)&255;h*=1099511628211ull;}}
// Observe the ordinary output adapter without changing its buffering or PCM.
// Wall-minus-thread-CPU inside device calls is reported separately from service
// work; raw elapsed field times remain available, including all output waiting.
class ObservedAudio final:public sr::host::AudioOutput {
    std::unique_ptr<sr::host::AudioOutput> inner;
public:
    double wall=0,cpu=0;
    explicit ObservedAudio(std::unique_ptr<sr::host::AudioOutput> value):inner(std::move(value)){}
    void submit(std::span<const short> samples) override {
        const auto began=Clock::now();const auto cpu_begin=cpu_ms();inner->submit(samples);
        const auto done=Clock::now();cpu=cpu_ms()-cpu_begin;wall=ms(began,done);
    }
    void silence() override {inner->silence();}
    void drain() override {inner->drain();}
#if SR_DIAGNOSTICS
    sr::host::AudioOutputStats stats() const override {return inner->stats();}
    std::wstring device_name() const override {return inner->device_name();}
#endif
};
sr::Input input(const std::vector<unsigned char>& bytes,unsigned field){
    const unsigned mask=bytes[field*2]|(unsigned(bytes[field*2+1])<<8);
    return {bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),bool(mask&32),
        bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
}
struct Completed {
    sr::PreparedField field;
    unsigned ordinal;
    int mode,heat;
    double core,cpu,job;
    std::string checkpoint,pcm_checkpoint;
};
struct Row {
    unsigned field;int mode,heat,frame,step;
    double core,cpu,job,producer_wait,video_wait,transform,composite,bezel,audio,present,work,late,gap;
    double foreground_cpu=0,output_wait=0,service=0;
};
}

// External production-code replay. The installed frontend and this probe share
// the same one-field worker, snapshot and image/media path. All core observation
// stays in the worker; SDL and media ownership stay in the foreground.
int main(int argc,char** argv){try {
    if(argc<7 || argc>9)throw std::runtime_error("Usage: pipeline_probe ASSETS INPUTS FIRST COUNT PREFIX headless|present|coverage [vsync] [audio=DRIVER]");
    const auto assets=std::filesystem::path(argv[1]);const unsigned first=std::stoul(argv[3]),count=std::stoul(argv[4]);
    const std::string prefix=argv[5],mode=argv[6];const bool coverage=mode=="coverage",present=mode=="present" || coverage;
    bool vsync=false;std::string audio_driver="dummy";
    if(mode!="headless" && !present)throw std::runtime_error("Invalid mode");
    for(int n=7;n<argc;++n) {
        const std::string flag=argv[n];
        if(flag=="vsync")vsync=true;
        else if(flag.starts_with("audio=") && flag.size()>6)audio_driver=flag.substr(6);
        else throw std::runtime_error("Invalid pipeline option");
    }
    std::ifstream fixture(argv[2],std::ios::binary);const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(fixture),{}};
    if(!count || bytes.size()%2 || std::uint64_t(first)+count>bytes.size()/2)throw std::runtime_error("Fixture/range mismatch");
    sr::load(assets);sr::use_disc_sync_timing();sr::load_disc_data(assets/"video/StarRider_H264.mp4");
    sr::SoundBoard sound(assets);sr::connect_sound(&sound);
    struct Disconnect{~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
    std::signal(SIGINT,interrupt);std::signal(SIGTERM,interrupt);
    std::uint64_t samples=0,audio_hash=14695981039346656037ull;
    auto compute=[&](unsigned ordinal) {
        const auto began=Clock::now();const auto cpu_begin=cpu_ms();
        auto field=sr::prepare_field(input(bytes,ordinal));
        const auto cpu_done=cpu_ms();const auto core_done=Clock::now();
        if(!field.request.redraw)throw std::runtime_error("Missing physical field");
        samples+=field.effects.size();
        for(const auto& sample:field.effects)for(float channel:sample)hash(audio_hash,std::bit_cast<std::uint32_t>(channel));
        const auto ticks=std::uint64_t(ordinal+1)*400400;
        if(sound.cycles()!=ticks/12 || samples!=(ticks/12)*48000/2000000)throw std::runtime_error("Sound clock/sample cadence changed");
        Completed result{std::move(field),ordinal,sr::read_memory(0xa10e),sr::read_memory(0xa1e9),ms(began,core_done),cpu_done-cpu_begin,0,{},{}};
        if((ordinal+1)%500==0) {
            std::uint64_t ram=14695981039346656037ull,image=ram;
            for(int address=0xa000;address<0xc000;++address)hash(ram,sr::read_memory(address));
            std::vector<std::uint32_t> check,reference,black(640*480,0xff000000u);
            result.field.overlay.composite(check,black);sr::composite(reference,black);
            if(check!=reference)throw std::runtime_error("Snapshot differs from live field");
            for(auto pixel:check)hash(image,pixel);
            const auto& r=result.field.request;
            std::ostringstream common;common<<ordinal+1<<','<<r.frame<<','<<r.step<<','<<r.displacement<<','<<r.expanded<<','<<sr::program_counter()<<','<<ram<<','<<image<<',';
            result.checkpoint=common.str()+std::to_string(samples)+'\n';
            result.pcm_checkpoint=common.str()+std::to_string(audio_hash)+','+std::to_string(samples)+'\n';
        }
        result.job=ms(began,Clock::now());return result;
    };
    std::ofstream checkpoints(prefix+".checkpoints.csv"),pcm(prefix+".pcm.csv");
    if(!checkpoints || !pcm)throw std::runtime_error("Cannot write checkpoints");
    auto record=[&](const Completed& result){checkpoints<<result.checkpoint;pcm<<result.pcm_checkpoint;checkpoints.flush();pcm.flush();};
    std::vector<Row> rows;rows.reserve(first+count);
    double interval_core=0;
    for(unsigned field=0;field<first && !interrupted;++field) {
        auto result=compute(field);record(result);const auto& r=result.field.request;
        rows.push_back({field,result.mode,result.heat,r.frame,r.step,result.core,result.cpu,result.job,0,0,0,0,0,0,0,result.job,0,0});
        interval_core+=result.core;
        if((field+1)%500==0){std::cout<<"warmup="<<field+1<<" mode="<<result.mode<<" core_mean_ms="<<interval_core/500<<std::endl;interval_core=0;}
    }
    if(interrupted)return 2;
    sr::linux_host::Options options;options.video_driver="wayland";options.renderer="opengles2";
    options.audio_driver=audio_driver;options.fullscreen="desktop";options.vsync=vsync;
    std::unique_ptr<sr::linux_host::Session> session;std::unique_ptr<sr::linux_host::Video> video;
    if(present){session=std::make_unique<sr::linux_host::Session>(options);video=std::make_unique<sr::linux_host::Video>(options);SDL_SetWindowTitle(video->window(),"Star Rider field pipeline replay");}
    auto observed=present?std::make_unique<ObservedAudio>(sr::linux_host::make_sdl_audio(options)):nullptr;
    auto* audio_observer=observed.get();
    Media media(assets/"video/StarRider_H264.mp4",std::move(observed));
    const auto bezel=sr::linux_host::load_bezel(assets/"frontal/frontal.bmp");
    const auto display_bezel=std::make_shared<const std::vector<std::uint32_t>>(bezel);
    sr::DisplayLayers layers;
    sr::FieldRenderer renderer;std::vector<std::uint32_t> pixels,output;
    sr::FieldPacer pacer;sr::linux_host::Waiter waiter;
    const auto measured_begin=Clock::now();auto previous_ready=measured_begin,first_ready=measured_begin;
    unsigned submitted=1,consumed=0,rebases=0,primings=0;
    sr::OrderedWorker<unsigned,Completed> worker(compute);worker.submit(first);
    std::cout<<"MEASUREMENT begin="<<first<<" count="<<count<<" diagnostics="<<SR_DIAGNOSTICS<<" pipeline=1 vsync="<<vsync<<" audio="<<audio_driver<<std::endl;
    for(unsigned field=first;field<first+count && !interrupted;++field) {
        if(video){SDL_Event e;while(SDL_PollEvent(&e))if(e.type==SDL_QUIT || (e.type==SDL_KEYDOWN && e.key.keysym.scancode==SDL_SCANCODE_ESCAPE))interrupted=1;}
        const auto began=Clock::now();const auto foreground_cpu_begin=cpu_ms();
        auto result=worker.finish();const auto acquired=Clock::now();
        if(result.ordinal!=field)throw std::runtime_error("Field order changed");
        ++consumed;
        if(field+1<first+count && !interrupted){worker.submit(field+1);++submitted;}
        const auto& prepared=result.field;const auto& r=prepared.request;
        auto wait_done=acquired,transform_done=acquired;
        if(renderer.needs_background(r)) {
            const auto& decoded=media.frame(r.frame);wait_done=Clock::now();
            renderer.background(decoded,r);transform_done=Clock::now();
        }
        if(r.step)media.prefetch_frame(r.frame+r.step);
        if(coverage)layers={renderer.background_pixels(),prepared.overlay,display_bezel,false};
        else prepared.overlay.composite(pixels,renderer.background_pixels()); // Installed geometry baseline.
        const auto composite_done=Clock::now();
        if(!coverage)sr::FieldRenderer::cabinet(pixels,bezel,false,output);const auto bezel_done=Clock::now();
        if(audio_observer){audio_observer->wall=0;audio_observer->cpu=0;}
        media.audio(r.frame,r.step,present,prepared.effects,{true,r.transport_enabled,r.seek,unsigned(prepared.effects.size())});
        const auto audio_done=Clock::now();const auto present_cpu_begin=cpu_ms();
        if(video){if(coverage)video->present_layers_at(layers,pacer.due(),field);else video->present_at(output,pacer.due(),field);}
        const auto ready=Clock::now();
        const auto foreground_cpu_done=cpu_ms();
        const double output_wait=(audio_observer?std::max(0.,audio_observer->wall-audio_observer->cpu):0.)+
            std::max(0.,ms(audio_done,ready)-(foreground_cpu_done-present_cpu_begin));
        const auto completion=pacer.complete(ready);
        if(completion.primed){first_ready=ready;++primings;}
        if(completion.rebased)++rebases;
        rows.push_back({field,result.mode,result.heat,r.frame,r.step,result.core,result.cpu,result.job,
            ms(began,acquired),ms(acquired,wait_done),ms(wait_done,transform_done),ms(transform_done,composite_done),ms(composite_done,bezel_done),
            ms(bezel_done,audio_done),ms(audio_done,ready),ms(began,ready),std::max(0.,ms(completion.due,ready)),ms(previous_ready,ready),
            foreground_cpu_done-foreground_cpu_begin,output_wait,std::max(0.,ms(began,ready)-output_wait)});
        previous_ready=ready;interval_core+=result.core;record(result);
        if((field+1)%500==0){std::cout<<"progress="<<field+1<<" mode="<<result.mode<<" core_mean_ms="<<interval_core/500<<std::endl;interval_core=0;}
        if(present)waiter.until(completion.due);
    }
    worker.stop();const auto finished=Clock::now();media.drain();
    std::ofstream csv(prefix+".csv");
    csv<<"field,mode,heat,frame,step,core_ms,core_cpu_ms,producer_job_ms,producer_wait_ms,video_wait_ms,transform_ms,composite_ms,bezel_ms,audio_ms,present_ms,work_ms,lateness_ms,ready_gap_ms,foreground_cpu_ms,output_wait_ms,service_ms\n";
    for(const auto& r:rows)csv<<r.field<<','<<r.mode<<','<<r.heat<<','<<r.frame<<','<<r.step<<','<<r.core<<','<<r.cpu<<','<<r.job<<','<<r.producer_wait<<','<<r.video_wait<<','<<r.transform<<','<<r.composite<<','<<r.bezel<<','<<r.audio<<','<<r.present<<','<<r.work<<','<<r.late<<','<<r.gap<<','<<r.foreground_cpu<<','<<r.output_wait<<','<<r.service<<'\n';
    if(!csv || !checkpoints || !pcm)throw std::runtime_error("Cannot finish logs");
    std::cout<<"complete fields="<<rows.size()<<" submitted="<<submitted<<" consumed="<<consumed<<" rebases="<<rebases
        <<" measured_wall_ms="<<ms(measured_begin,finished)<<" samples="<<samples<<" sound_cycles="<<sound.cycles()
        <<" startup_primings="<<primings<<" steady_wall_ms="<<ms(first_ready,finished)<<std::endl;
    if(!interrupted && (submitted!=count || consumed!=count))throw std::runtime_error("Field delivery count changed");
    return interrupted?2:0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
