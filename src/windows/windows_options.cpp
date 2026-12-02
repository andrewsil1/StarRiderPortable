#include "windows_options.hpp"
#include <map>
#include <set>
#include <stdexcept>
namespace sr::windows_host {
namespace {
#if SR_DIAGNOSTICS
const std::set<std::string> switches{"presentation-check","media-check","no-inhibition"};
const std::set<std::string> values{"geometry-check","disc-data",
    "scripted-check","trace","preview","text-check","playback-quiet",
    "playback-check","scene-check","headless","start-field","recorded-inputs"};
#else
const std::set<std::string> switches{},values{};
#endif
struct Diagnostics {std::string mode,value;std::map<std::string,std::string> supplements;};
void partition(const std::vector<std::string>& args,std::vector<std::string>& common,
               Diagnostics& result,bool config,std::vector<std::string>* origins=nullptr,
               const std::vector<std::string>* original=nullptr) {
    bool mode_seen=false;std::string supplement_seen;
    for(std::size_t i=0;i<args.size();++i) {
        const auto start=i;const auto& arg=args[i];
        auto key=arg.starts_with("--") ? arg.substr(2) : "";
        const auto equal=key.find('=');const auto suffix=equal==std::string::npos ? "" : key.substr(equal+1);
        key=key.substr(0,equal);
        if(switches.contains(key) || values.contains(key)) {
#if !SR_DIAGNOSTICS
            throw std::invalid_argument("Debug-only Windows option: --"+key);
#else
            std::string value;
            if((config && equal==std::string::npos) || values.contains(key)) {
                if(!config && (key=="headless" || key=="scripted-check") &&
                   (i+1==args.size() || args[i+1].starts_with("--")))value="15000";
                else {
                    if(++i==args.size())throw std::invalid_argument("Missing value for "+arg);
                    value=args[i];
                }
            } else value=equal==std::string::npos ? "on" : suffix;
            if(switches.contains(key)) {
                if(value!="on" && value!="off")throw std::invalid_argument(arg+": expected on or off");
                if(value=="off") {if(result.mode=="--"+key) {result.mode.clear();result.value.clear();result.supplements.clear();}continue;}
                value.clear();
            }
            if(key=="start-field" || key=="recorded-inputs") {
                if(!supplement_seen.empty() && supplement_seen!=key)throw std::invalid_argument("Choose start-field or recorded-inputs, not both");
                supplement_seen=key;
                if(!config)result.supplements.clear();
                result.supplements[key]=value;
            } else {
                if(mode_seen)throw std::invalid_argument("Select only one Windows diagnostic mode per layer");
                if(!config && result.mode!="--"+key)result.supplements.clear();
                mode_seen=true;result.mode="--"+key;result.value=value;
            }
#endif
        } else {
            static const std::set<std::string> unsupported{"video-driver","renderer","audio-driver","audio-device",
                "display","drm-device","scale","vsync","integer-scale","audio-buffer-samples","audio-queue-ms",
                "grab-mouse","replay","warmup","metrics","prepare-ahead","worker-affinity"};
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
    linux_host::ArgumentLayers common;Diagnostics diagnostics;
    partition(layers.config,common.config,diagnostics,true,&common.origins,&layers.origins);
    partition(layers.cli,common.cli,diagnostics,false);
    linux_host::Options defaults;
    defaults.fullscreen="desktop";
    // Preserve the Windows host's keyboard-only defaults. Controllers are opt-in.
    defaults.steering_axis="none";defaults.drive_axis="none";
    defaults.joysticks.emplace_back("default","none");
    Options result;result.runtime=linux_host::parse_layers(common,defaults,false);
    if(result.runtime.fullscreen=="exclusive")throw std::invalid_argument("Windows fullscreen supports off or desktop");
    if(!result.runtime.assets.empty()) {
        const auto path=result.runtime.assets.u8string();result.legacy.emplace_back(path.begin(),path.end());
    }
#if SR_DIAGNOSTICS
    if(!diagnostics.supplements.empty() && diagnostics.mode!="--playback-check" && diagnostics.mode!="--playback-quiet")
        throw std::invalid_argument("Playback supplements require a non-legacy playback mode");
    if(!diagnostics.mode.empty()) {
        if(diagnostics.mode=="--presentation-check")result.legacy.clear();
        result.legacy.push_back(diagnostics.mode);
        if(!diagnostics.value.empty())result.legacy.push_back(diagnostics.value);
        for(const auto& [key,value]:diagnostics.supplements) {result.legacy.push_back("--"+key);result.legacy.push_back(value);}
    }
    const bool presentation=diagnostics.mode=="--presentation-check";
#else
    const bool presentation=false;
#endif
    if(result.runtime.assets.empty() && !presentation && !result.runtime.help &&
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
  --rf-media FILE --no-save Play indexed 720x524 MP4
  --rf-record FILE          Record control inputs from a cold start

State and startup:
  --nvram FILE              Save file (default ASSETS/NVRAM-modern.bin)
  --no-save                 Suppress NVRAM writes (default off)
  --startup-cache[=on|off]   Restore cached startup milestone (default on)
  --real-time-startup        Pace startup at emulated speed (default off)
Display and audio:
  --fullscreen off|desktop  Default desktop; off uses a resizable window
  --size WIDTHxHEIGHT       Window client size (default 640x480)
  --video-filter auto|cubic|bilinear|none  Disc sampling (auto uses cubic)
  --no-audio                Silent host output (default off)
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
  --geometry-check DIR      Export transform geometry images
  --disc-data FILE           Use captured decoded disc packets
  --scripted-check [N]       Scripted gameplay check (default 15000)
  --headless [N]             Neutral-input steps (default 15000)
  --trace FILE.csv           Scripted state/command trace
  --preview FILE.ppm         Scripted final composite
  --text-check DIR           Scripted overlay snapshots
  --playback-check FILE.csv  Bounded playback audit
  --playback-quiet FILE.json Quieter bounded playback audit
  --scene-check DIR          Decode fixed scene/seek frames
  --media-check              Validate media seeks/audio
  --no-inhibition            Permissive sync timing comparison
  --start-field N | --recorded-inputs FILE  Playback supplements (choose one)
)"
#endif
    ;
}
}
