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
    return "Usage: starrider [ASSETS | --assets DIRECTORY] [--config FILE] [options]\n"
        "Windows uses Direct3D 11/WASAPI. Config syntax and input bindings match the SDL host.\n"
        "Windows defaults: borderless desktop fullscreen, centered 4:3, keyboard-only; NVRAM in the asset directory.\n"
        "Controllers: --joystick ALIAS=index:N or name:NAME[#N] (WinMM IDs).\n"
        "Keys: letters/digits, arrows, F1..F24, modifiers, named keys, or vkNN (virtual-key decimal).\n"
        "--bind ACTION=SOURCE[&SOURCE...] supports key/button/axis/hat and !released conditions.\n"
        "--steering-axis/--throttle-axis/--drive-axis and calibration use signed 16-bit ranges.\n"
        "--nvram FILE --no-save[=on|off] --no-audio[=on|off] --no-bezel[=on|off]\n"
        "--startup-cache[=on|off] Restore cached success milestone (default on).\n"
        "--real-time-startup[=on|off] Pace startup at emulated speed (default off).\n"
        "--fullscreen off|desktop (default desktop); off enables a resizable window.\n"
        "--video-filter auto|cubic|bilinear|none (auto uses cubic on Windows).\n"
        "--frames N --size WIDTHxHEIGHT --background-input[=on|off] --test-inputs --list-devices\n"
        "--config FILE --no-config --help; CLI overrides config, booleans accept =on|off.\n"
#if SR_DIAGNOSTICS
        "Debug diagnostic CLI modes are also config keys (e.g. headless = 15000).\n"
#endif
        ;
}
}
