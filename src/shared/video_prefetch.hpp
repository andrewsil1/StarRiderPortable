#pragma once
#include "media.hpp"
#include "decoder_ffmpeg.hpp"
#include <algorithm>
#include <array>
#include <condition_variable>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <map>
#include <mutex>
#include <thread>
namespace sr_video {
inline std::vector<std::int64_t> legacy_index(const std::filesystem::path& file) {
    std::ifstream index(std::filesystem::path(file).concat(".frames"));
    std::vector<std::int64_t> timestamps;
    for (std::int64_t stamp; index >> stamp;) timestamps.push_back(stamp);
    if (timestamps.empty() || !std::is_sorted(timestamps.begin(), timestamps.end()))
        throw std::runtime_error("Missing or invalid .frames index");
    return timestamps;
}

struct Decoder {
    sr::media::VideoDecoder video;
    std::vector<std::int64_t> timestamps;
    std::vector<std::uint32_t> last;
    int current = -1;
    struct CachedFrame {
        int ordinal = -1;
        std::uint64_t age = 0;
        std::vector<std::uint32_t> pixels;
    };
    std::array<CachedFrame, 8> recent;
    std::uint64_t cache_age = 0;
    void keep_last_frame() {
        if (current < 0 || last.empty())
            return;
        auto slot = std::min_element(recent.begin(), recent.end(),
                                     [](const auto &a, const auto &b) { return a.age < b.age; });
        for (auto it = recent.begin(); it != recent.end(); ++it)
            if (it->ordinal == current) {
                slot = it;
                break;
            }
        // Swap buffers so the evicted allocation can be reused by the decoder.
        slot->pixels.swap(last);
        slot->ordinal = current;
        slot->age = ++cache_age;
    }

explicit Decoder(const std::filesystem::path& file) : Decoder(file, legacy_index(file), 760, 488) {}
Decoder(const std::filesystem::path& file, std::vector<std::int64_t> index, int width, int height)
    : video(file, width, height), timestamps(std::move(index)) {}
const std::vector<std::uint32_t> &frame(int ordinal) {
    if (ordinal < 0 || ordinal >= int(timestamps.size()))
        throw std::out_of_range("Disc frame " + std::to_string(ordinal));
    if (ordinal == current)
        return last;
    for (auto &entry : recent)
        if (entry.ordinal == ordinal) {
            entry.age = ++cache_age;
            // A cache hit must not move current: it describes the decoder's
            // position, which may be ahead of this displayed cached frame.
            return entry.pixels;
        }
    const auto target=timestamps[ordinal];
    // The FFmpeg decoder first checks retained predecessors on a backward
    // correction, and seeks only if that exact frame was not retained.
    if (current < 0 || ordinal > current+8) video.seek(target);
    keep_last_frame();
    last=video.decode(target);
    current=ordinal;
    return last;
}

};

class Prefetch {
    static constexpr unsigned cache_limit = 12;
    struct Entry {
        std::shared_ptr<const std::vector<std::uint32_t>> pixels;
        std::uint64_t age;
    };
    std::mutex mutex;
    std::condition_variable changed;
    bool stopping = false, initialized = false;
    int demand = -1, hint_target = -1, total = 0;
    std::exception_ptr initialization_error, demand_error;
    std::map<int, Entry> cache;
    std::uint64_t age = 0;
    SR_DIAGNOSTIC(Media::VideoStats counters;)
    std::shared_ptr<const std::vector<std::uint32_t>> displayed;
    std::thread worker;
    void run(const std::filesystem::path &file, std::vector<std::int64_t> index, int width, int height) noexcept {
        try {
            {
                Decoder decoder(file, std::move(index), width, height); // Only this worker owns the decoder.
                std::unique_lock lock(mutex);
                total = int(decoder.timestamps.size());
                initialized = true;
                changed.notify_all();
                while (!stopping) {
                    changed.wait(lock, [&] { return stopping || demand >= 0 || hint_target >= 0; });
                    if (stopping) break;
                    const bool speculative = demand < 0;
                    const int target = speculative ? hint_target : demand;
                    if (speculative) hint_target = -1;
                    if (cache.contains(target)) {
                        if (!speculative) { demand = -1; changed.notify_all(); }
                        continue;
                    }
                    lock.unlock();
                    std::shared_ptr<const std::vector<std::uint32_t>> pixels;
                    std::exception_ptr error;
                    try { pixels = std::make_shared<const std::vector<std::uint32_t>>(decoder.frame(target)); }
                    catch (...) { error = std::current_exception(); }
                    lock.lock();
                    SR_DIAGNOSTIC(++counters.decodes;)
                    SR_DIAGNOSTIC(counters.speculative_decodes += speculative;)
                    if (pixels) {
                        if (cache.size() >= cache_limit) {
                            auto oldest = std::min_element(cache.begin(), cache.end(),
                                [](const auto &a, const auto &b) { return a.second.age < b.second.age; });
                            cache.erase(oldest);
                        }
                        cache.insert_or_assign(target, Entry{std::move(pixels), ++age});
                    }
                    // Failed speculation is retried on explicit demand; it cannot
                    // poison unrelated frames or expose an approximate image.
                    if (demand == target) {
                        demand_error = error;
                        demand = -1;
                    }
                    changed.notify_all();
                }
            }
        } catch (...) {
            std::lock_guard lock(mutex);
            initialization_error = std::current_exception();
            initialized = true;
            changed.notify_all();
        }
    }
  public:
    explicit Prefetch(const std::filesystem::path &file) : Prefetch(file, legacy_index(file), 760, 488) {}
    Prefetch(const std::filesystem::path &file, std::vector<std::int64_t> index, int width, int height)
        : worker([this, file, index=std::move(index), width, height]() mutable {
            run(file, std::move(index), width, height);
        }) {
        std::unique_lock lock(mutex);
        changed.wait(lock, [&] { return initialized; });
        if (initialization_error) {
            auto error = initialization_error;
            lock.unlock();
            worker.join();
            std::rethrow_exception(error);
        }
    }
    ~Prefetch() {
        { std::lock_guard lock(mutex); stopping = true; }
        changed.notify_all();
        worker.join();
    }
    // Foreground API is single-producer, matching Media. The immutable shared
    // image remains valid until its next frame() call even after cache eviction.
    const std::vector<std::uint32_t> &frame(int ordinal) {
        SR_DIAGNOSTIC(const auto start = std::chrono::steady_clock::now();)
        std::unique_lock lock(mutex);
        if (ordinal < 0 || ordinal >= total) throw std::out_of_range("Disc frame " + std::to_string(ordinal));
        SR_DIAGNOSTIC(++counters.requests;)
        SR_DIAGNOSTIC(if (cache.contains(ordinal)) ++counters.hits;)
        if (!cache.contains(ordinal)) {
            SR_DIAGNOSTIC(++counters.misses;)
            demand_error = nullptr;
            demand = ordinal;
            hint_target = -1;
            changed.notify_all();
            changed.wait(lock, [&] { return demand < 0 || initialization_error; });
            if (initialization_error) std::rethrow_exception(initialization_error);
            if (demand_error) std::rethrow_exception(demand_error);
        }
        auto &entry = cache.at(ordinal);
        entry.age = ++age;
        displayed = entry.pixels;
        // Only the transport's explicit hint selects speculation. A repeated
        // frame (for a held field or changed pan) must not replace a +3/+4
        // transport prediction with ordinal+1 and make the decoder backtrack.
        SR_DIAGNOSTIC(counters.foreground_wait_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::steady_clock::now() - start).count();)
        return *displayed;
    }
    // The texture uploader can retain the immutable cache entry without
    // copying it. It may outlive both displayed and the cache slot.
    std::shared_ptr<const std::vector<std::uint32_t>> frame_shared(int ordinal) {
        frame(ordinal);
        return displayed;
    }
    void hint(int ordinal) {
        std::lock_guard lock(mutex);
        if (ordinal >= 0 && ordinal < total && !cache.contains(ordinal)) hint_target = ordinal;
        else hint_target = -1;
        changed.notify_all();
    }

#if SR_DIAGNOSTICS
    Media::VideoStats stats() {
        std::lock_guard lock(mutex);
        auto result = counters;
        result.cached_frames = unsigned(cache.size());
        return result;
    }
#endif

};
} // namespace sr_video
