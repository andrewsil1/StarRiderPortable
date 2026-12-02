#pragma once
#include "audio_output.hpp"
#include "host.hpp"
#include "linux_options.hpp"
#include "sdl_coverage.hpp"
#include <SDL.h>
#include <array>
#include <map>
#include <memory>
#include <string>

namespace sr::linux_host {
class Session {
  public:
    explicit Session(const Options& options);
    ~Session();
    Session(const Session&)=delete;
    Session& operator=(const Session&)=delete;
};
void list_drivers();
void list_devices();


class Video final : public host::VideoOutput {
    SDL_Window* window_=nullptr;
    SDL_Renderer* renderer_=nullptr;
    SDL_Texture* texture_=nullptr;
    unsigned texture_width_=640,texture_height_=480;
    bool integer_scale_=false;
    DisplayCompositor compositor_;
    std::vector<std::uint32_t> composed_;
    std::unique_ptr<GpuCoverage> gpu_;
    void upload(const std::vector<std::uint32_t>& pixels,unsigned width,unsigned height);
    void draw_layers(const DisplayLayers& layers);
  public:
    explicit Video(const Options& options);
    ~Video() override;
    Video(const Video&)=delete;
    Video& operator=(const Video&)=delete;
    SDL_Window* window() const {return window_;}
    std::pair<unsigned,unsigned> output_size() const;
    void set_vsync(bool enabled);
    void present_at(const std::vector<std::uint32_t>& pixels,host::Deadline deadline,std::uint64_t field) override;
    void present_layers_at(const DisplayLayers& layers,host::Deadline deadline,std::uint64_t field) override;
    void check_error() const override {}
    std::vector<std::uint32_t> readback() const;
    std::vector<std::uint32_t> readback_layers(const DisplayLayers& layers);
    std::vector<std::uint32_t> readback_layers_at(const DisplayLayers& layers,unsigned width,unsigned height);
    std::uint64_t bezel_revision() const {return gpu_?gpu_->bezel_revision():compositor_.bezel_revision();}
};

class Controls final : public host::Controls {
    struct Impl;
    std::unique_ptr<Impl> p;
  public:
    Controls(SDL_Window* window,const Options& options);
    ~Controls() override;
    void pump();
    Input sample() override;
    bool quit_requested() const;
    bool take_bezel_toggle();
    int take_volume_change();
    std::string axis_report() const;
};

class SdlAudioOutput : public host::AudioOutput {
  public:
    virtual void set_volume(unsigned percent)=0;
};
std::unique_ptr<SdlAudioOutput> make_sdl_audio(const Options& options, bool windows_quad=false);
BezelArtwork load_bezel_artwork(const std::filesystem::path& file);
// Canonical 640x480 pixels retained for existing diagnostic probes.
std::vector<std::uint32_t> load_bezel(const std::filesystem::path& file);

class Waiter final : public host::Waiter {
  public:
    void until(host::Deadline deadline) override;
};
} // namespace sr::linux_host
