// SDL is the Linux and cabinet host for the same board model used on
// Windows. Board execution and picture preparation can overlap; SDL
// presentation stays on the host thread that owns its window.
#include "sdl_host.hpp"
#include "media.hpp"
#include "decoder_ffmpeg.hpp"
#include "rf_presentation.hpp"
#include "sound_board.hpp"
#include "timing.hpp"
#include "field_pipeline.hpp"
#include "startup.hpp"
#include "startup_cache.hpp"
#include "staged_worker.hpp"
#include "worker_partition.hpp"
#include <algorithm>
#include <csignal>
#include <cstdlib>
#include <cmath>
#include <atomic>
#include <fstream>
#include <iostream>
#include <string_view>
#include <variant>

namespace {
// Signals may arrive on a board/decoder thread as well as the SDL owner.
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted=false;
void interrupt(int) {interrupted.store(true,std::memory_order_relaxed);}
struct ControlField {sr::Input input;bool hide_bezel;unsigned ordinal;};
struct CapturedField {
    sr::PreparedField field;bool hide_bezel;unsigned ordinal;
    std::array<sr::RfScannedField,3> rf;
    sr::RfInputRecord input_record{};
};
struct Picture {
    sr::VideoRequest request;
    std::vector<short> pcm;
    unsigned ordinal;
    std::optional<sr::DisplayLayers> layers;
    sr::RfInputRecord input_record{};
    bool accelerating=false;
    bool preview=false;
};
using sr::rf_replay_input;

}
int main(int argc,char** argv) {
    try {
        using namespace sr::linux_host;
        auto options=parse_options(std::vector<std::string>(argv+1,argv+argc));
        if((options.rf_warmup && options.rf_replay.empty()) ||
           (!options.rf_metrics.empty() && !options.frames))
            throw std::invalid_argument("RF warmup requires replay; RF metrics require bounded --frames");
        if(!options.rf_record.empty() && (options.rf_warmup ||
            !options.nvram_explicit || std::filesystem::exists(options.nvram)))
            throw std::invalid_argument("RF recording requires cold NVRAM at a new --nvram path and no warmup");
        // Automated input and timing runs must not change the player's NVRAM.
        if(!options.no_save && (!options.rf_replay.empty() || !options.rf_record.empty() || !options.rf_metrics.empty()))
            throw std::invalid_argument("RF replay, recording and metrics require --no-save");
        if(options.help) {
            std::cout << usage();
            sr::media::write_ffmpeg_notice(std::cout);
            return 0;
        }
        if(options.list_drivers) {list_drivers();return 0;}
        sr::WorkerPartition partition(options.worker_affinity && !options.test_inputs && !options.list_devices);
        if(!options.test_inputs && !options.list_devices) {
            if(options.renderer=="auto")options.renderer="opengles2";
            if(options.renderer!="opengles2" && options.renderer!="opengl")
                throw std::invalid_argument("Indexed playback requires an OpenGL renderer");
        }
        SDL_SetMainReady();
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
#ifdef SR_RF_VALIDATION
        if(video && std::getenv("SR_RF_VALIDATION_CAPTURE"))SDL_HideWindow(video->window());
#endif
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
        const bool use_nvram_path = options.no_save || std::filesystem::exists(options.nvram);
        sr::load(options.assets, use_nvram_path ? options.nvram : std::filesystem::path{});
        sr::use_disc_sync_timing();
        sr::SoundBoard sound(options.assets);sr::connect_sound(&sound);
        struct Disconnect {~Disconnect(){sr::connect_sound(nullptr);}} disconnect;
        const auto file=options.rf_media.empty() ? options.assets/"video/StarRider_Indexed.mp4" : options.rf_media;
#ifdef _WIN32
        constexpr bool native_quad=true;
#else
        constexpr bool native_quad=false;
#endif
        Media media(file,Media::IndexedRf{},native_quad?4:2);
        sr::load_indexed_rf(media);
        const auto rf_replay=sr::read_rf_replay(options.rf_replay);
        for(unsigned i=0;i<options.rf_warmup;++i) {
            sr::tick(rf_replay_input(rf_replay,i));
            sr::take_sound_audio();
        }
        sr::RfRecorder rf_recording(options.rf_record);
        using Clock=std::chrono::steady_clock;
        struct RfSample {
            unsigned field; int picture;
            std::int64_t ready, audio, present, interval;
        };
        std::vector<RfSample> rf_metrics;
        if(!options.rf_metrics.empty())rf_metrics.reserve(options.frames);
        auto audio=options.no_audio ? std::unique_ptr<SdlAudioOutput>{} : make_sdl_audio(options,native_quad);
        // Master gain is applied after mixing so it doesn't change the
        // balance of the LaserDisc and the generated effects.
        int volume=80;
        if(audio) {
            if(audio->channels()!=media.audio_channels())throw std::runtime_error("Audio output layout differs from mix");
            audio->set_volume(unsigned(volume));
        }
        const auto bezel=load_bezel_artwork(sr::preferred_bezel_path(options.assets/"frontal"));bool hide_bezel=options.no_bezel;
        const auto display_bezel=bezel.pixels;
        sr::RfPresentation rf_presentation(options.deinterlace);
        sr::FieldPacer pacer;unsigned rebases=0,fields=0;
        sr::Startup startup(options.real_time_startup);
        sr::StartupCache cache(options.nvram,options.startup_cache && !options.real_time_startup && !options.no_save);
        std::optional<sr::PreparedField> cached_field;
        bool startup_pending=!options.real_time_startup;
        bool seed_rf_at_startup=startup_pending;
        const auto startup_began=std::chrono::steady_clock::now();
        // Core state has one owner; preparation sees only captured field copies.
        // SDL events and device calls stay on main. The optional preparation
        // stage overlaps their blocking waits, with two fields of lookahead and
        // two recycled output buffers. Every normal-run field is consumed once.
        const bool recording=bool(rf_recording);
        auto compute=[&,configured=false](ControlField controls) mutable {
            if(!configured){partition.board_thread();configured=true;}
            auto field=cached_field ? std::move(*cached_field) : sr::prepare_field(controls.input);
            cached_field.reset();cache.observe(field);
            CapturedField captured{std::move(field),controls.hide_bezel,controls.ordinal,sr::rf_recent_scans()};
            if(recording)captured.input_record=sr::rf_input_record(controls.input);
            return captured;
        };
        auto prepare=[&](CapturedField captured,std::monostate) {
            Picture result{captured.field.request,{},captured.ordinal};
            result.input_record=captured.input_record;
            result.accelerating=startup.skip_output(captured.field.startup_ready);
            result.preview=result.accelerating && startup.sample_video(std::chrono::steady_clock::now());
            if(result.accelerating && !result.preview)return result;
            const auto& request=result.request;
            if(request.redraw) {
                result.layers.emplace(sr::DisplayLayers{{},captured.field.overlay,display_bezel,
                    captured.hide_bezel,bezel.width,bezel.height});
                if(seed_rf_at_startup && !result.accelerating) {
                    rf_presentation.prime_startup(media,captured.rf);
                    seed_rf_at_startup=false;
                }
                result.layers->foreground=options.foreground;
                rf_presentation.update(*result.layers,media,captured.rf.back(),request);
                const auto& effects=captured.field.effects;
                if(!result.accelerating)result.pcm=media.audio(request.frame,request.step,effects,
                    {request.transport_enabled,request.seek,unsigned(effects.size())});
            }
            return result;
        };
        // Both pipeline shapes consume exactly one cabinet input per guest
    // field. Preparing the next picture early must not deliver input twice
    // or let a skipped display update skip an emulated field.
    using BoardWorker=sr::OrderedWorker<ControlField,CapturedField>;
        using Pipeline=sr::StagedWorker<ControlField,CapturedField,Picture,std::monostate>;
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
            if(!rf_replay.empty())input=rf_replay_input(rf_replay,field+options.rf_warmup);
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
        Clock::time_point last_end{};
        while(pending && !interrupted && (!options.frames || fields<options.frames)) {
            auto picture=[&]() {
                if(pipeline) {
                    auto result=pipeline->finish();
                    pending=following && !interrupted;
                    if(pending) {
                        std::optional<ControlField> next;
                        if(!options.frames || fields+2<options.frames) {
                            auto next_control=sample_input(fields+2);
                            if(!interrupted && !controls.quit_requested())next=std::move(next_control);
                            else pending=false;
                        }
                        if(pending) {
                            following=next.has_value();pipeline->submit(std::move(next),std::monostate{});
                        }
                    }
                    return result;
                }
                auto captured=worker->finish();
                pending=false;
                if(!interrupted && (!options.frames || fields+1<options.frames)) {
                    auto next=sample_input(fields+1);pending=!controls.quit_requested();
                    if(pending)worker->submit(std::move(next));
                }
                return prepare(std::move(captured),std::monostate{});
            }();
            if(picture.ordinal!=fields)throw std::runtime_error("Presentation field order changed");
            // Record only consumed fields, not inputs sampled speculatively.
            if(recording)rf_recording.append(fields,picture.input_record);
            const auto& request=picture.request;
            const bool accelerating=picture.accelerating;
            if(startup_pending && !accelerating) {
                if(video && options.vsync)video->set_vsync(true);
                startup_pending=false;
                std::cout<<"Startup: normal pacing at output field="<<fields+1
                         <<" accelerated_seconds="<<std::chrono::duration<double>(std::chrono::steady_clock::now()-startup_began).count()
                         <<" vsync="<<(options.vsync ? "on" : "off")<<std::endl;
            }
            // Establish the same prepared-output release epoch as Windows.
            // Device completion never becomes the following field's origin.
            const auto completion=accelerating ? sr::FieldPacer::Schedule{std::chrono::steady_clock::now(),false,false}
                                              : pacer.schedule(std::chrono::steady_clock::now());
            const auto rf_prepared=Clock::now();
            if(!accelerating)waiter.until(completion.due);
            const auto rf_released=Clock::now();
            if(!accelerating && request.redraw && audio)audio->submit(picture.pcm);
            const auto rf_audio=Clock::now();
            if((!accelerating || picture.preview) && request.redraw && video) {
#ifdef SR_RF_VALIDATION
                const auto ordinal=fields+options.rf_warmup;
                if(std::getenv("SR_RF_VALIDATION_CAPTURE") &&
                   (ordinal==8337 || ordinal==10480 || ordinal==10481 || ordinal==10517 || ordinal==10518)) {
                    const auto pixels=video->readback_layers_at(*picture.layers,options.width,options.height);
                    std::ofstream out("reference-"+std::to_string(ordinal)+".argb",std::ios::binary);
                    out.write(reinterpret_cast<const char*>(pixels.data()),pixels.size()*sizeof(pixels[0]));
                    if(!out)throw std::runtime_error("Cannot save reference GPU readback");
                }
                if(!std::getenv("SR_RF_VALIDATION_CAPTURE"))
#endif
                    video->present_layers_at(*picture.layers,completion.due,fields);
            }
            const auto ready=std::chrono::steady_clock::now();
            if(!options.rf_metrics.empty()) {
                    const auto ns=[](auto t){return std::chrono::duration_cast<std::chrono::nanoseconds>(t).count();};
                    rf_metrics.push_back({fields+options.rf_warmup,request.frame,
                        ns(rf_prepared-completion.due),
                        ns(rf_audio-rf_released),ns(ready-rf_audio),
                        last_end==Clock::time_point{} ? 0 : ns(ready-last_end)});
                    last_end=ready;
            }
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
        rf_recording.finish();
        if(!options.rf_metrics.empty()) {
            std::ofstream f(options.rf_metrics);
            f<<"field,picture,ready_minus_due_ns,audio_ns,draw_and_present_ns,completion_interval_ns\n";
            for(const auto& s:rf_metrics)
                f<<s.field<<','<<s.picture<<','
                 <<s.ready<<','<<s.audio<<','<<s.present<<','<<s.interval<<'\n';
            if(!f)throw std::runtime_error("Cannot finish RF timings");
        }
        std::cout<<"fields="<<fields<<" deadline_rebases="<<rebases<<'\n';
    }catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
