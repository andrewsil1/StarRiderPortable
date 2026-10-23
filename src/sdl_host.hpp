#pragma once
#include "audio_output.hpp"
#include "host.hpp"
#include "linux_options.hpp"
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
  public:
    explicit Video(const Options& options);
    ~Video() override;
    Video(const Video&)=delete;
    Video& operator=(const Video&)=delete;
    SDL_Window* window() const {return window_;}
    void present_at(const std::vector<std::uint32_t>& pixels,host::Deadline deadline,std::uint64_t field) override;
    void check_error() const override {}
    std::vector<std::uint32_t> readback() const;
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
    std::string axis_report() const;
};

std::unique_ptr<host::AudioOutput> make_sdl_audio(const Options& options);
std::vector<std::uint32_t> load_bezel(const std::filesystem::path& file);

class Waiter final : public host::Waiter {
  public:
    void until(host::Deadline deadline) override;
};
} // namespace sr::linux_host
