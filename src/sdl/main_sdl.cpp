#include "sdl_host.hpp"
#include "frontend.hpp"
#include "media.hpp"
#include "sound_board.hpp"
#include "timing.hpp"
#include "field_pipeline.hpp"
#include "startup.hpp"
#include "startup_cache.hpp"
#include "staged_worker.hpp"
#include "worker_partition.hpp"
#include "field_output_audit.hpp"
#include <algorithm>
#include <csignal>
#include <atomic>
#include <fstream>
#include <iostream>

namespace {
// Signals may arrive on a board/decoder thread as well as the SDL owner.
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted=false;
void interrupt(int) {interrupted.store(true,std::memory_order_relaxed);}
struct ControlField {sr::Input input;bool hide_bezel;unsigned ordinal;};
struct CapturedField {
    sr::PreparedField field;bool hide_bezel;unsigned ordinal;
    SR_DIAGNOSTIC(std::string checkpoint;)
};
struct Picture {
    sr::VideoRequest request;
    std::vector<std::uint32_t> pixels;
    std::vector<short> pcm;
    unsigned ordinal;
    std::optional<sr::DisplayLayers> layers;
    bool accelerating=false;
    bool preview=false;
    SR_DIAGNOSTIC(double core_ms=0,preparation_ms=0;)
    SR_DIAGNOSTIC(std::string checkpoint;)
};
#if SR_DIAGNOSTICS
sr::Input replay_input(const std::vector<unsigned char>& bytes,unsigned field) {
    if(std::size_t(field)*2+1>=bytes.size())throw std::runtime_error("Replay exhausted");
    const unsigned mask=bytes[field*2]|(unsigned(bytes[field*2+1])<<8);
    return {bool(mask&1),bool(mask&2),bool(mask&4),bool(mask&8),bool(mask&16),
        bool(mask&64),bool(mask&128),bool(mask&256),bool(mask&512),bool(mask&1024),bool(mask&2048)};
}
#endif
}
int main(int argc,char** argv) {
    try {
        using namespace sr::linux_host;
        const auto options=parse_options(std::vector<std::string>(argv+1,argv+argc));
        if(options.help) {std::cout<<usage();return 0;}
        if(options.list_drivers) {list_drivers();return 0;}
        sr::WorkerPartition partition(options.worker_affinity && !options.test_inputs && !options.list_devices);
        Session session(options);
        if(options.list_devices) {list_devices();return 0;}
        std::signal(SIGINT,interrupt);std::signal(SIGTERM,interrupt);
        std::unique_ptr<Video> video;
        if(options.video_driver!="none") {
            auto video_options=options;
            // Sampled previews must not inherit the normal renderer's refresh
            // wait. Restore the requested VSync setting at the startup boundary.
            if(!options.real_time_startup && !options.test_inputs)video_options.vsync=false;
            video=std::make_unique<Video>(video_options);
        }
        Controls controls(video ? video->window() : nullptr,options);Waiter waiter;
        if(options.test_inputs) {
            std::vector<std::uint32_t> pixels(640*480,0xff101010);
            std::string previous;
            sr::FrameCadence cadence(true);auto deadline=std::chrono::steady_clock::now();
            for(unsigned field=0;!interrupted && (!options.frames || field<options.frames);++field) {
                controls.pump();const auto input=controls.sample();if(controls.quit_requested())break;
                const std::string report=controls.axis_report()+"steer="+std::to_string(input.steering_position)+
                    " throttle="+std::to_string(input.throttle_position)+" brake="+std::to_string(input.down ? 3 : std::max(0,input.brake_position))+" buttons="+
                    std::to_string(input.turbo)+std::to_string(input.coin)+
                    std::to_string(input.start1)+std::to_string(input.start2)+
                    " volume-change="+std::to_string(controls.take_volume_change())+
                    " Gray="+(input.steering_position<0 ? "-" : std::to_string(sr::cabinet::steering_bits(input.steering_position)))+
                    "/"+(input.throttle_position<0 ? "-" : std::to_string(sr::cabinet::throttle_bits(input.throttle_position)));
                if(report!=previous) {std::cout<<report<<std::endl;if(video)SDL_SetWindowTitle(video->window(),report.c_str());previous=report;}
                if(video)video->present_at(pixels,deadline,field);deadline+=cadence.next();waiter.until(deadline);
            }
            return 0;
        }
        // Seed a new per-user state location from the supplied asset NVRAM,
        // preserving the established startup configuration on first launch.
        sr::load(options.assets,std::filesystem::exists(options.nvram) ? options.nvram : std::filesystem::path{});
        sr::use_disc_sync_timing();
        sr::SoundBoard sound(options.assets);sr::connect_sound(&sound);
        struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
        const auto file=options.assets/"video/StarRider_H264.mp4";sr::load_disc_data(file);
#if SR_DIAGNOSTICS
        std::vector<unsigned char> replay;
        sr::FieldOutputAudit audit;
        if(!options.replay.empty()) {
            std::ifstream in(options.replay,std::ios::binary);
            if(!in)throw std::runtime_error("Cannot open replay");
            replay.assign(std::istreambuf_iterator<char>(in),{});
            if(replay.empty() || replay.size()%2)throw std::runtime_error("Invalid replay length");
        }
        for(unsigned field=0;field<options.warmup;++field) {
            sr::tick(replay_input(replay,field));const auto effects=sr::take_sound_audio();
            if(!options.metrics.empty())audit.observe_sound(effects);
        }
        struct Timing {double core,producer_wait,preparation,audio,present,work,late,timer;};std::vector<Timing> timings;
        if(!options.metrics.empty())timings.reserve(options.frames);
        auto milliseconds=[](auto a,auto b){return std::chrono::duration<double,std::milli>(b-a).count();};
#endif
        auto audio=options.no_audio ? std::unique_ptr<SdlAudioOutput>{} : make_sdl_audio(options);
        int volume=100;
        Media media(file,std::unique_ptr<sr::host::AudioOutput>{});
        const auto bezel=load_bezel_artwork(sr::preferred_bezel_path(options.assets/"frontal"));bool hide_bezel=options.no_bezel;
        const auto display_bezel=bezel.pixels;
        sr::FieldRenderer renderer;std::vector<std::uint32_t> output;
        const auto disc_sampling=sr::disc_sampling_mode(options.video_filter);
        renderer.retain_disc_source(video && disc_sampling!=sr::DiscSampling::current);
        SR_DIAGNOSTIC(sr::DisplayCompositor diagnostic_compositor;)
        sr::FieldPacer pacer;unsigned rebases=0,fields=0;
        sr::Startup startup(options.real_time_startup);
        sr::StartupCache cache(options.nvram,options.startup_cache && !options.real_time_startup && !options.no_save
            SR_DIAGNOSTIC(&& replay.empty() && options.metrics.empty() && !options.warmup));
        std::optional<sr::PreparedField> cached_field;
        bool startup_pending=!options.real_time_startup;
        const auto startup_began=std::chrono::steady_clock::now();
        // Core state has one owner; preparation sees only captured field copies.
        // SDL events and device calls stay on main. The optional preparation
        // stage overlaps their blocking waits, with two fields of lookahead and
        // two recycled output buffers. Every normal-run field is consumed once.
        auto compute=[&,configured=false](ControlField controls) mutable {
            if(!configured){partition.board_thread();configured=true;}
            auto field=cached_field ? std::move(*cached_field) : sr::prepare_field(controls.input);
            cached_field.reset();cache.observe(field);
            CapturedField captured{std::move(field),controls.hide_bezel,controls.ordinal};
            SR_DIAGNOSTIC(if(!options.metrics.empty())captured.checkpoint=audit.core(controls.ordinal+options.warmup+1,captured.field);)
            return captured;
        };
        auto prepare=[&](CapturedField captured,std::vector<std::uint32_t> recycled) {
            SR_DIAGNOSTIC(const auto began=std::chrono::steady_clock::now();)
            Picture result{captured.field.request,std::move(recycled),{},captured.ordinal};
            result.accelerating=startup.skip_output(captured.field.startup_ready);
            result.preview=result.accelerating && startup.sample_video(std::chrono::steady_clock::now());
            SR_DIAGNOSTIC(result.core_ms=captured.field.core_ms;)
            SR_DIAGNOSTIC(result.checkpoint=std::move(captured.checkpoint);)
            if(result.accelerating && !result.preview SR_DIAGNOSTIC(&& options.metrics.empty()))return result;
            const auto& request=result.request;
            if(request.redraw) {
                if(renderer.needs_background(request))renderer.background(media.frame(request.frame),request);
                if(request.step)media.prefetch_frame(request.frame+request.step);
                result.layers.emplace(sr::DisplayLayers{std::move(result.pixels),captured.field.overlay,display_bezel,captured.hide_bezel,bezel.width,bezel.height});
                result.layers->background=renderer.background_pixels();
                result.layers->disc_source=renderer.disc_source();
                result.layers->disc_displacement=request.displacement;
                result.layers->disc_expanded=request.expanded;
                result.layers->disc_full_gpu=disc_sampling==sr::DiscSampling::full;
                SR_DIAGNOSTIC(if(!options.metrics.empty()) {
                    diagnostic_compositor.compose(*result.layers,640,480,result.pixels);
                })
                const auto& effects=captured.field.effects;
                if(!result.accelerating SR_DIAGNOSTIC(|| !options.metrics.empty()))result.pcm=media.audio(request.frame,request.step,false,effects,
                    {true,request.transport_enabled,request.seek,unsigned(effects.size())});
            }
            SR_DIAGNOSTIC(result.preparation_ms=milliseconds(began,std::chrono::steady_clock::now());)
            return result;
        };
        using BoardWorker=sr::OrderedWorker<ControlField,CapturedField>;
        using Pipeline=sr::StagedWorker<ControlField,CapturedField,Picture,std::vector<std::uint32_t>>;
        std::optional<BoardWorker> worker;
        std::optional<Pipeline> pipeline;
        if(options.prepare_ahead)pipeline.emplace(compute,prepare);else worker.emplace(compute);
        std::cout<<"Threads: prepare_ahead="<<(options.prepare_ahead?"on":"off")
                 <<" board_cpu="<<partition.board_cpu()<<'\n';
        auto sample_input=[&](unsigned field) {
            controls.pump();auto input=controls.sample();
            const int change=controls.take_volume_change();
            if(change && audio) {
                const int adjusted=std::clamp(volume+change,0,100);
                if(adjusted!=volume) {
                    volume=adjusted;audio->set_volume(unsigned(volume));
                    std::cout<<"Output volume: "<<volume<<"%\n";
                }
            }
            if(controls.take_bezel_toggle())hide_bezel=!hide_bezel;
#if SR_DIAGNOSTICS
            if(!replay.empty())input=replay_input(replay,field+options.warmup);
#else
            (void)field;
#endif
            return ControlField{input,hide_bezel,field};
        };
        auto first_input=sample_input(0);
        cached_field=cache.restore();
        bool pending=!interrupted && !controls.quit_requested();
        bool following=false;
        if(pending) {
            if(pipeline) {
                std::optional<ControlField> next;
                if(!options.frames || options.frames>1) {
                    auto next_control=sample_input(1);
                    if(!interrupted && !controls.quit_requested())next=std::move(next_control);
                }
                following=next.has_value();pipeline->start(std::move(first_input),std::move(next));
            } else worker->submit(std::move(first_input));
        }
        while(pending && !interrupted && (!options.frames || fields<options.frames)) {
#if SR_DIAGNOSTICS
            const auto began=std::chrono::steady_clock::now();
#endif
            SR_DIAGNOSTIC(auto acquired=began;)
            auto picture=[&]() {
                if(pipeline) {
                    auto result=pipeline->finish();
                    SR_DIAGNOSTIC(acquired=std::chrono::steady_clock::now();)
                    pending=following && !interrupted;
                    if(pending) {
                        std::optional<ControlField> next;
                        if(!options.frames || fields+2<options.frames) {
                            auto next_control=sample_input(fields+2);
                            if(!interrupted && !controls.quit_requested())next=std::move(next_control);
                            else pending=false;
                        }
                        if(pending) {
                            following=next.has_value();pipeline->submit(std::move(next),std::move(output));
                        }
                    }
                    return result;
                }
                auto captured=worker->finish();
                SR_DIAGNOSTIC(acquired=std::chrono::steady_clock::now();)
                pending=false;
                if(!interrupted && (!options.frames || fields+1<options.frames)) {
                    auto next=sample_input(fields+1);pending=!controls.quit_requested();
                    if(pending)worker->submit(std::move(next));
                }
                return prepare(std::move(captured),std::move(output));
            }();
            if(picture.ordinal!=fields)throw std::runtime_error("Presentation field order changed");
            const auto& request=picture.request;
            const bool accelerating=picture.accelerating;
            if(startup_pending && !accelerating) {
                if(video && options.vsync)video->set_vsync(true);
                startup_pending=false;
                std::cout<<"Startup: normal pacing at output field="<<fields+1
                         <<" accelerated_seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-startup_began).count()
                         <<" vsync="<<(options.vsync ? "on" : "off")<<std::endl;
            }
            SR_DIAGNOSTIC(const auto prepared_done=std::chrono::steady_clock::now();)
            // Establish the same prepared-output release epoch as Windows.
            // Device completion never becomes the following field's origin.
            const auto completion=accelerating ? sr::FieldPacer::Schedule{std::chrono::steady_clock::now(),false,false}
                                              : pacer.schedule(std::chrono::steady_clock::now());
            if(!accelerating)waiter.until(completion.due);
            SR_DIAGNOSTIC(const auto released=std::chrono::steady_clock::now();)
            if(!accelerating && request.redraw && audio)audio->submit(picture.pcm);
            SR_DIAGNOSTIC(const auto audio_done=std::chrono::steady_clock::now();)
            if((!accelerating || picture.preview) && request.redraw && video)video->present_layers_at(*picture.layers,completion.due,fields);
            const auto ready=std::chrono::steady_clock::now();
#if SR_DIAGNOSTICS
            if(!options.metrics.empty())timings.push_back({picture.core_ms,milliseconds(began,acquired),picture.preparation_ms,
                milliseconds(released,audio_done),milliseconds(audio_done,ready),milliseconds(began,ready)-milliseconds(prepared_done,released),
                std::max(0.,milliseconds(completion.due,ready)),milliseconds(prepared_done,released)});
            if(!options.metrics.empty())audit.output(fields+options.warmup+1,picture.request,picture.pixels,picture.pcm,std::move(picture.checkpoint));
#endif
            if(picture.layers)output=std::move(picture.layers->background);
            // Keep field cadence across isolated late fields. Bound recovery after
            // suspension so the host does not burst seconds of stale gameplay.
            if(completion.rebased)++rebases;
            ++fields;
        }
        // Join before saving NVRAM or disconnecting/destroying the sound board.
        // Cancellation can abandon the bounded lookahead. Preparation may be
        // waiting for core, so it must join before core/media lifetime ends.
        if(pipeline)pipeline->stop();if(worker)worker->stop();
        if(audio)audio->drain();
        if(!options.no_save) {
            if(!options.nvram.parent_path().empty())std::filesystem::create_directories(options.nvram.parent_path());
            auto temporary=options.nvram;temporary+=".tmp";
            sr::save(temporary);std::filesystem::rename(temporary,options.nvram);
        }
#if SR_DIAGNOSTICS
        if(!options.metrics.empty()) {
            std::ofstream out(options.metrics);if(!out)throw std::runtime_error("Cannot write metrics");
            out<<"field,core_ms,producer_wait_ms,preparation_ms,audio_ms,present_ms,work_ms,lateness_ms,timer_ms\n";
            for(unsigned i=0;i<timings.size();++i) {const auto& t=timings[i];out<<i<<','<<t.core<<','<<t.producer_wait<<','<<t.preparation<<','<<t.audio<<','<<t.present<<','<<t.work<<','<<t.late<<','<<t.timer<<'\n';}
            if(!out)throw std::runtime_error("Cannot finish metrics");
            if(options.frames && fields==options.frames && !interrupted)audit.require_last(options.warmup+fields);
            audit.save(options.metrics);
        }
#endif
        std::cout<<"fields="<<fields<<" deadline_rebases="<<rebases<<'\n';
    }catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
