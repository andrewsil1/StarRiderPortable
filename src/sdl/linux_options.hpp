#pragma once
#include "build_config.hpp"
#include "cabinet_controls.hpp"
#include "deinterlace_options.hpp"
#include "foreground_filter.hpp"
#include <filesystem>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace sr::linux_host {
struct Options {
    std::filesystem::path assets, nvram, rf_media, rf_replay, rf_metrics, rf_record;
    DeinterlaceOptions deinterlace;
    ForegroundFilter foreground;
    std::string video_driver="auto", renderer="auto", audio_driver="auto", audio_device;
    int display=0, drm_device=-1, width=640, height=480;
    std::string fullscreen="desktop", scale="nearest";
    bool vsync=true, integer_scale=false, no_audio=false, no_save=false, no_bezel=false;
    bool prepare_ahead=false, worker_affinity=true;
    bool real_time_startup=false, startup_cache=true;
    bool grab_mouse=false, background_input=false, help=false, list_drivers=false;
    bool list_devices=false, test_inputs=false, nvram_explicit=false;
    unsigned rf_warmup=0;
    unsigned audio_samples=512, audio_queue_ms=64, frames=0;
    float axis_threshold=.35f;
    int mouse_threshold=1;
    std::string steering_axis="default:0",throttle_axis="none";
    std::string drive_axis="auto";
    cabinet::DriveCalibration drive;
    cabinet::SteeringCalibration steering;
    cabinet::ThrottleCalibration throttle;
    std::vector<std::pair<std::string,std::string>> joysticks, bindings;
};
struct ArgumentLayers {std::vector<std::string> config,cli,origins;};
// Return the number of arguments consumed, or zero for an unrelated option.
std::size_t apply_foreground_option(ForegroundFilter& options,std::span<const std::string> args);
std::size_t apply_deinterlace_option(DeinterlaceOptions& options,std::span<const std::string> args);
ArgumentLayers read_arguments(const std::vector<std::string>& args);
Options parse_layers(const ArgumentLayers& layers,Options options={},bool require_assets=true);
Options parse_options(const std::vector<std::string>& args);
std::string usage();
} // namespace sr::linux_host
