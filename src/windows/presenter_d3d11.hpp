#pragma once
#include "build_config.hpp"
#include "host.hpp"
#include "disc_sampling.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <chrono>
#include <filesystem>
#include <windows.h>

class Presenter : public sr::host::VideoOutput {
    struct Impl;
    std::unique_ptr<Impl> p;

  public:

#if SR_DIAGNOSTICS
    struct Stats {
        bool valid = false;
        unsigned present_count = 0, refresh_count = 0;
        std::int64_t sync_qpc = 0;
        std::uint64_t enqueued = 0, presented = 0, replaced = 0, expired = 0;
        std::uint64_t hidden = 0, refresh_repeats_estimate = 0, log_overflow = 0;
        unsigned queue_depth = 0, queue_high_water = 0;
        double maximum_age_ms = 0;
        double maximum_queue_age_ms = 0;
    };
    struct PresentationRecord {
        std::uint64_t field = 0;
        std::int64_t due_qpc = 0, begin_qpc = 0, return_qpc = 0;
        unsigned present_count = 0, refresh_count = 0;
        bool dxgi_valid = false;
    };

#endif
    explicit Presenter(HWND window,sr::VideoFilter filter=sr::VideoFilter::automatic);
    ~Presenter() override;
    void present(const std::vector<std::uint32_t> &pixels);
    void present_at(const std::vector<std::uint32_t> &pixels,
                    std::chrono::steady_clock::time_point deadline, std::uint64_t field_id) override;
    void present_layers_at(const sr::DisplayLayers& layers,sr::host::Deadline deadline,std::uint64_t field) override;
#if SR_DIAGNOSTICS
    void verify_pixels();
#endif
#if SR_DIAGNOSTICS
    Stats stats() const;
#endif
#if SR_DIAGNOSTICS
    std::wstring device_name() const;
#endif
    // Copy only after a run; records are in memory, bounded to 65,536 presents.
#if SR_DIAGNOSTICS
    std::vector<PresentationRecord> presentation_records() const;
#endif
    bool drain(std::chrono::milliseconds timeout = std::chrono::milliseconds(500));
#if SR_DIAGNOSTICS
    void write_telemetry(const std::filesystem::path& path) const;
#endif
    void check_error() const override;
};
