#pragma once
#include "host.hpp"
#include "linux_options.hpp"
#include <windows.h>
#include <array>
#include <map>
#include <memory>
namespace sr::host {
class Win32Controls final : public Controls {
    struct Impl;std::unique_ptr<Impl> p;
  public:
    struct JoystickState {
        bool attached=false;std::array<int,6> axes{};unsigned axis_count=0;
        std::array<bool,32> buttons{};unsigned hat=0;
    };
    struct State {
        bool focused=true;std::array<bool,256> keys{};
        std::map<std::string,JoystickState> joysticks;
        unsigned mouse_buttons=0;int mouse_x=0,mouse_y=0;
    };
    explicit Win32Controls(HWND owner,const linux_host::Options& options);
    ~Win32Controls() override;
    Input sample() override;
    // Same evaluator as live input, with an explicit sampled state for checks.
    Input sample(const State& state);
    bool quit_requested() const;
    bool take_bezel_toggle();
    static void list_devices();
};
} // namespace sr::host
