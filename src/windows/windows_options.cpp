#include "windows_options.hpp"
#include <set>
#include <stdexcept>
namespace sr::windows_host {
namespace {
void partition(const std::vector<std::string>& args,std::vector<std::string>& common,
               bool& presentation_check,bool config,std::vector<std::string>* origins=nullptr,
               const std::vector<std::string>* original=nullptr) {
    for(std::size_t i=0;i<args.size();++i) {
        const auto start=i;const auto& arg=args[i];
        auto key=arg.starts_with("--") ? arg.substr(2) : "";
        const auto equal=key.find('=');const auto suffix=equal==std::string::npos ? "" : key.substr(equal+1);
        key=key.substr(0,equal);
        if(key=="presentation-check") {
#if SR_DIAGNOSTICS
            std::string value=equal==std::string::npos ? "on" : suffix;
            if(config && equal==std::string::npos && i+1<args.size())value=args[++i];
            if(value!="on" && value!="off")throw std::invalid_argument("--presentation-check expects on or off");
            presentation_check=value=="on";
#else
            throw std::invalid_argument("--presentation-check requires a Debug build");
#endif
        } else {
            static const std::set<std::string> unsupported{"video-driver","renderer","audio-driver","audio-device",
                "display","drm-device","scale","vsync","integer-scale","audio-buffer-samples","audio-queue-ms",
                "grab-mouse","prepare-ahead","worker-affinity"};
            if(unsupported.contains(key))throw std::invalid_argument("SDL-only option is unavailable in the Windows D3D11/WASAPI host: --"+key);
            common.push_back(arg);
            if(origins)origins->push_back(original && start<original->size() ? (*original)[start] : "config: ");
            // Config is a sequence of key/value pairs except common boolean = switches.
            if(config && equal==std::string::npos && i+1<args.size()) {
                common.push_back(args[++i]);
                if(origins)origins->push_back(original && i<original->size() ? (*original)[i] : "config: ");
            } else if(!config && arg.starts_with("--") && equal==std::string::npos) {
                const std::set<std::string> flags{"startup-cache","real-time-startup","no-save","integer-scale","no-audio","no-bezel","grab-mouse",
                    "background-input","list-drivers","list-devices","test-inputs","help","steering-invert"};
                if(!flags.contains(key) && i+1<args.size())common.push_back(args[++i]);
            }
        }
    }
}
}
Options parse_options(const std::vector<std::string>& args) {
    const auto layers=linux_host::read_arguments(args);
    linux_host::ArgumentLayers common;bool presentation_check=false;
    partition(layers.config,common.config,presentation_check,true,&common.origins,&layers.origins);
    partition(layers.cli,common.cli,presentation_check,false);
    linux_host::Options defaults;
    // Preserve the Windows host's keyboard-only defaults. Controllers are opt-in.
    defaults.steering_axis="none";defaults.drive_axis="none";
    defaults.joysticks.emplace_back("default","none");
    Options result;result.runtime=linux_host::parse_layers(common,defaults,false);
    if(result.runtime.fullscreen=="exclusive")throw std::invalid_argument("Windows fullscreen supports off or desktop");
    result.presentation_check=presentation_check;
    if(result.runtime.assets.empty() && !presentation_check && !result.runtime.help &&
       !result.runtime.list_devices && !result.runtime.test_inputs && !result.runtime.list_drivers)
        throw std::invalid_argument("Asset directory required; use --help");
    return result;
}
std::string usage() {
    return R"(Usage: starrider [ASSETS | --assets DIRECTORY] [options]
Windows: Direct3D 11 / WASAPI. CLI overrides config; switches accept =on|off.
Help and configuration:
  --help, -h, /?             Print options and exit immediately, ignoring config/other arguments
  --config FILE             Read KEY = VALUE (default ./starrider.conf)
  --no-config               Skip config; last file-selection control wins
  --assets DIRECTORY        Game data; also accepted as positional ASSETS
Indexed LaserDisc media:
  --rf-media FILE           Play indexed 720x524 MP4
  --deinterlace_mode matched-weave|rolling-weave  Default: matched-weave
  --rolling_gain 0.0-1.0    Retained-field gain in rolling weave (default 0.8)
  --adaptive_fade true|false Restore retained-field brightness after settling (default false)
  --rf-record FILE          Record control inputs from a cold start

State and startup:
  --nvram FILE              Save file (default ASSETS/NVRAM-modern.bin)
  --no-save                 Suppress NVRAM writes (default off)
  --startup-cache[=on|off]   Restore cached startup milestone (default on)
  --real-time-startup        Pace startup at emulated speed (default off)
Display and audio:
  --fullscreen off|desktop  Default desktop; off uses a resizable window
  --size WIDTHxHEIGHT       Window client size (default 640x480)
  --no-audio                Silent host output (default off)
  --foreground-filter on|off Gaussian foreground softening (default on)
  --foreground-sigma-x N     Horizontal spread in foreground pixels, 0..0.8 (default 0.32)
  --foreground-sigma-y N     Vertical spread in foreground pixels, 0..0.8 (default 0.16)
  --no-bezel                Hide bezel (default off; F1 toggles at runtime)
Controls:
  --joystick ALIAS=SELECTOR Repeatable: auto, none, index:N, name:NAME[#N]
  --bind ACTION=SOURCE[&SOURCE...]  Repeat for alternatives; ! requires release
                            Sources: key:NAME, button:ALIAS:N, axis:ALIAS:N:neg|pos,
                            hat:ALIAS:0:up|down|left|right, mouse:N,
                            mouse-x:neg|pos, mouse-y:neg|pos, none
                            Actions: left/right/up/down/turbo/start1/start2/coin/
                            test/advance/reset/quit/bezel
  --steering-axis ALIAS:N|none  Default none (keyboard); axes N=0..5
  --steering-calibration MIN:CENTER:MAX  Default -32768:0:32767
  --steering-invert         Reverse absolute steering (default off)
  --steering-deadzone N     Fraction 0 <= N < 1 (default 0)
  --throttle-axis ALIAS:N|none  Separate pedal (default none)
  --throttle-calibration RELEASED:FULL  Default -32768:32767
  --drive-axis auto|ALIAS:N|none  Combined throttle/brake (default none)
  --drive-calibration FORWARD:CENTER:BACK  Default -32768:0:32767
  --brake-threshold N       Backward travel fraction (default 0.35)
  --axis-threshold N        Digital direction fraction (default 0.35)
  --mouse-threshold N       Movement per sample (default 1)
  --background-input       Allow unfocused controls (default off)
Inspection and run limits:
  --frames N                Exit after N fields/input samples (0 = unlimited)
  --list-drivers            List host adapters and exit
  --list-devices            List WinMM controllers and exit
  --test-inputs             Inspect controls without game assets
Full reference: docs/OPTIONS.md; templates: starrider-windows.conf.
)"
#if SR_DIAGNOSTICS
    R"(Debug only (select one mode; also available as config keys):
  --presentation-check      Synthetic D3D readback (no assets required)
)"
#endif
    ;
}
}
