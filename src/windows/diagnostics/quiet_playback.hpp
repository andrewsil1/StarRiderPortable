#pragma once
#include "core.hpp"
#include "media.hpp"
#include "presenter_d3d11.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>

// Optional bounded replay instrumentation. Construct before the timer origin;
// record without formatting or disk I/O, then export only after both drains.
namespace sr::diagnostics {
class QuietPlayback {
    using Clock = std::chrono::steady_clock;
    struct Row {
        unsigned field; int frame, step;
        double start, core, video, compose, timer, present, audio, late;
        std::uint64_t cycles, sound, samples;
        double output_wait, core_compute;
        std::uint64_t image_hash;
    };
    struct Queue { unsigned field; Media::OutputStats stats; };
    std::vector<Row> rows;
    std::vector<Queue> queues;
    std::uint64_t request_hash = 14695981039346656037ull, pcm_hash = request_hash, samples = 0;
    std::uint64_t pixel_hash = request_hash;
    double previous_output_wait = 0;
    static double ms(Clock::time_point a, Clock::time_point b) {
        return std::chrono::duration<double, std::milli>(b-a).count();
    }
    static void hash(std::uint64_t &h, std::uint64_t value) { h ^= value; h *= 1099511628211ull; }
public:
    explicit QuietPlayback(unsigned fields) { rows.reserve(fields); queues.reserve(fields/60+2); }
    void record(unsigned field, const sr::VideoRequest &r, const std::vector<short> &pcm,
                Clock::time_point origin, Clock::time_point begin, Clock::time_point core,
                Clock::time_point video, Clock::time_point composed, Clock::time_point paint_begin,
                Clock::time_point painted, Clock::time_point audio, Clock::time_point deadline,
                std::uint64_t sound_cycles, Media &media, const sr::TimingState &timing,
                std::uint64_t master_ticks, const std::vector<std::uint32_t>& pixels,
                double core_compute) {
        if (rows.size() == rows.capacity()) throw std::runtime_error("Quiet replay capacity exceeded");
        for (auto v : {std::uint64_t(r.frame), std::uint64_t(r.step), std::uint64_t(r.displacement),
                       std::uint64_t(r.expanded), std::uint64_t(r.seek), std::uint64_t(r.transport_enabled),
                       std::uint64_t(r.redraw), master_ticks, timing.cycles}) hash(request_hash, v);
        std::uint64_t image_hash=14695981039346656037ull;
        for(auto pixel:pixels)hash(image_hash,pixel);
        hash(pixel_hash,image_hash);
        for (short value : pcm) {
            auto u = std::uint16_t(value);
            pcm_hash ^= u & 255; pcm_hash *= 1099511628211ull;
            pcm_hash ^= u >> 8; pcm_hash *= 1099511628211ull;
        }
        samples += pcm.size()/media.audio_channels();
        const auto output_stats=media.output_stats();
        const double output_wait=output_stats.busy_slot_wait_ms-previous_output_wait;
        previous_output_wait=output_stats.busy_slot_wait_ms;
        rows.push_back({field,r.frame,r.step,ms(origin,begin),ms(begin,core),ms(core,video),
            ms(video,composed),ms(composed,paint_begin),ms(paint_begin,painted),ms(painted,audio),
            ms(deadline,audio),timing.cycles,sound_cycles,samples,output_wait,core_compute,image_hash});
        if(field%60==59) queues.push_back({field,output_stats});
    }
    void write(const std::filesystem::path &output, Media &media, Presenter &presenter,
               unsigned rebases, std::uint64_t sound_cycles, Clock::time_point origin,
               Clock::time_point workload_done, const Media::OutputStats &workload_stats) const {
        const auto s=media.output_stats(); const auto d=sr::diagnostic_state();
        const auto p=presenter.stats(); const auto v=media.video_stats();
        LARGE_INTEGER frequency; QueryPerformanceFrequency(&frequency);
        std::ofstream json(output);
        json << "{\n\"mask\":14,\n\"fields\":"<<rows.size()<<",\n\"workload_seconds\":"<<ms(origin,workload_done)/1000
             <<",\n\"request_hash\":"<<request_hash<<",\n\"pcm_hash\":"<<pcm_hash<<",\n\"pixel_hash\":"<<pixel_hash
             <<",\n\"ram_hash\":"<<d.ram_hash<<",\n\"vram_hash\":"<<d.vram_hash<<",\n\"nvram_hash\":"<<d.nvram_hash
             <<",\n\"cycles\":"<<sr::timing_state().cycles<<",\n\"sound_cycles\":"<<sound_cycles
             <<",\n\"audio_channels\":"<<media.audio_channels()
             <<",\n\"rendered_samples\":"<<s.rendered_samples<<",\n\"submitted_samples\":"<<s.submitted_samples
             <<",\n\"played_samples\":"<<s.played_samples<<",\n\"resets\":"<<s.resets
             <<",\n\"busy_slot_resets\":"<<s.busy_slot_resets<<",\n\"deadline_rebases\":"<<rebases
             <<",\n\"qpc_frequency\":"<<frequency.QuadPart
             <<",\n\"workload_busy_slot_waits\":"<<workload_stats.busy_slot_waits
             <<",\n\"workload_busy_slot_wait_ms\":"<<workload_stats.busy_slot_wait_ms
             <<",\n\"workload_observed_empty_queue_events\":"<<workload_stats.observed_empty_queue_events
             <<",\n\"completion_wait_timeouts\":"<<s.completion_wait_timeouts
             <<",\n\"video_requests\":"<<v.requests<<",\n\"video_hits\":"<<v.hits<<",\n\"video_misses\":"<<v.misses
             <<",\n\"presentation_presented\":"<<p.presented<<",\n\"presentation_replaced\":"<<p.replaced
             <<",\n\"presentation_expired\":"<<p.expired<<",\n\"presentation_hidden\":"<<p.hidden
             <<",\n\"presentation_queue_depth\":"<<p.queue_depth<<",\n\"presentation_log_overflow\":"<<p.log_overflow<<"\n}\n";
        std::ofstream table(output.wstring()+L".fields.csv");
        table<<"field,frame,step,start_ms,core_ms,video_ms,compose_ms,timer_ms,presentation_call_ms,audio_ms,lateness_ms,cycles,sound_cycles,samples,output_wait_ms,core_compute_ms,image_hash\n";
        for(const auto&r:rows)table<<r.field<<','<<r.frame<<','<<r.step<<','<<r.start<<','<<r.core<<','<<r.video<<','<<r.compose<<','<<r.timer<<','<<r.present<<','<<r.audio<<','<<r.late<<','<<r.cycles<<','<<r.sound<<','<<r.samples<<','<<r.output_wait<<','<<r.core_compute<<','<<r.image_hash<<'\n';
        std::ofstream queue_file(output.wstring()+L".queues.csv");
        queue_file<<"field,queued_samples,active_buffers,resets,busy_resets\n";
        for(const auto&q:queues)queue_file<<q.field<<','<<q.stats.queued_samples<<','<<q.stats.active_buffers<<','<<q.stats.resets<<','<<q.stats.busy_slot_resets<<'\n';
        presenter.write_telemetry(std::filesystem::path(output.wstring()+L".presents.csv"));
        json.flush(); table.flush(); queue_file.flush();
        if(!json || !table || !queue_file) throw std::runtime_error("Quiet replay export failed");
    }
};
} // namespace sr::diagnostics
