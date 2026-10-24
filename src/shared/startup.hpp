#pragma once
#include <chrono>
namespace sr {
// One host-startup transition. Never changes CPU/device clocks or skips fields.
// Failed diagnostics or an unrecognized ROM restore ordinary pacing after two
// emulated minutes, so a missing success message cannot leave turbo on forever.
class Startup {
    bool accelerating;
    unsigned fields=0;
    using Clock=std::chrono::steady_clock;
    Clock::time_point next_preview{};
    bool preview_started=false;
public:
    explicit Startup(bool real_time):accelerating(!real_time) {}
    bool skip_output(bool ready) {
        if(!accelerating)return false;
        if(ready || ++fields>=7200) {accelerating=false;return false;}
        return true;
    }
    // Sample by host time so previews stay responsive across fast/slow hosts.
    // No waiting and no backlog: a delayed preview simply uses the latest field.
    bool sample_video(Clock::time_point now) {
        if(preview_started && now<next_preview)return false;
        preview_started=true;next_preview=now+std::chrono::milliseconds(100);
        return true;
    }
};
}
