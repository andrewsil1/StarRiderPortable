#include "linux_options.hpp"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <set>
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace sr::linux_host {
namespace {
std::filesystem::path utf8_path(const std::string& text) {return std::filesystem::path(std::u8string(text.begin(),text.end()));}
unsigned number(std::string_view value,unsigned low,unsigned high,const std::string& name) {
    unsigned result=0;
    const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),result);
    if(error!=std::errc{} || end!=value.data()+value.size() || result<low || result>high)
        throw std::invalid_argument(name+": expected integer "+std::to_string(low)+".."+std::to_string(high));
    return result;
}
std::pair<std::string,std::string> assignment(const std::string& value,const std::string& name) {
    const auto split=value.find('=');
    if(split==0 || split==std::string::npos || split+1==value.size())
        throw std::invalid_argument(name+": expected NAME=VALUE");
    return {value.substr(0,split),value.substr(split+1)};
}
std::vector<int> calibration(const std::string& text,unsigned count) {
    std::vector<int> values;std::size_t start=0;
    for(;;) {
        const auto split=text.find(':',start),end=split==std::string::npos ? text.size() : split;
        int value=0;const auto [last,error]=std::from_chars(text.data()+start,text.data()+end,value);
        if(error!=std::errc{} || last!=text.data()+end || value<-32768 || value>32767)
            throw std::invalid_argument("Calibration requires signed 16-bit axis endpoints separated by colons");
        values.push_back(value);if(split==std::string::npos)break;start=split+1;
    }
    if(values.size()!=count)throw std::invalid_argument("Wrong number of calibration endpoints");
    return values;
}
}
std::size_t apply_deinterlace_option(DeinterlaceOptions& options,std::span<const std::string> args) {
    if(args.empty())return 0;
    const std::string_view arg=args.front();
    const auto equal=arg.find('=');
    const auto name=arg.substr(0,equal);
    if(name!="--deinterlace_mode" && name!="--rolling_gain" && name!="--adaptive_fade")return 0;

    const bool separate=equal==std::string_view::npos;
    if(separate && (args.size()<2 || args[1].starts_with("--")))
        throw std::invalid_argument("Missing value for "+std::string(name));
    const std::string_view value=separate ? std::string_view(args[1]) : arg.substr(equal+1);
    if(name=="--deinterlace_mode") {
        if(value=="matched-weave")options.mode=DeinterlaceMode::matched_weave;
        else if(value=="rolling-weave")options.mode=DeinterlaceMode::rolling_weave;
        else throw std::invalid_argument("--deinterlace_mode expects matched-weave or rolling-weave");
    } else if(name=="--rolling_gain") {
        float gain=0;
        const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),gain);
        if(error!=std::errc{} || end!=value.data()+value.size() || !std::isfinite(gain) || gain<0 || gain>1)
            throw std::invalid_argument("--rolling_gain expects a number from 0.0 through 1.0");
        options.rolling_gain=gain;
    } else {
        if(value!="true" && value!="false")throw std::invalid_argument("--adaptive_fade expects true or false");
        options.adaptive_fade=value=="true";
    }
    return separate ? 2 : 1;
}
std::size_t apply_foreground_option(ForegroundFilter& filter,std::span<const std::string> args) {
    if(args.empty())return 0;
    const std::string_view arg=args.front();
    const auto equal=arg.find('=');
    const auto name=arg.substr(0,equal);
    if(name!="--foreground-filter" && name!="--foreground-sigma-x" && name!="--foreground-sigma-y")return 0;
    const bool separate=equal==std::string_view::npos;
    if(separate && (args.size()<2 || args[1].starts_with("--")))
        throw std::invalid_argument("Missing value for "+std::string(name));
    const std::string_view value=separate ? std::string_view(args[1]) : arg.substr(equal+1);
    if(name=="--foreground-filter") {
        if(value!="on" && value!="off")throw std::invalid_argument("--foreground-filter expects on or off");
        filter.enabled=value=="on";
    } else {
        float sigma=0;
        const auto [end,error]=std::from_chars(value.data(),value.data()+value.size(),sigma);
        if(error!=std::errc{} || end!=value.data()+value.size() || !std::isfinite(sigma) || sigma<0 || sigma>.8f)
            throw std::invalid_argument(std::string(name)+" expects a number from 0.0 through 0.8");
        (name=="--foreground-sigma-x"?filter.sigma_x:filter.sigma_y)=sigma;
    }
    return separate ? 2 : 1;
}
void apply_options(Options& options,const std::vector<std::string>& args) {
    for(std::size_t i=0;i<args.size();++i) {
        const auto remaining=std::span(args).subspan(i);
        auto consumed=apply_deinterlace_option(options.deinterlace,remaining);
        if(!consumed)consumed=apply_foreground_option(options.foreground,remaining);
        if(consumed) {i+=consumed-1;continue;}
        const auto& arg=args[i];
        const auto value=[&]() -> const std::string& {
            if(++i==args.size())throw std::invalid_argument("Missing value for "+arg);
            return args[i];
        };
        // Boolean switches accept =on/=off so CLI can undo a config setting.
        const auto equal=arg.find('=');
        if(equal!=std::string::npos) {
            const auto name=arg.substr(0,equal),setting=arg.substr(equal+1);
            bool* flag=nullptr;
            if(name=="--startup-cache")flag=&options.startup_cache;
            else if(name=="--real-time-startup")flag=&options.real_time_startup;
            else if(name=="--no-save")flag=&options.no_save;
            else if(name=="--integer-scale")flag=&options.integer_scale;
            else if(name=="--no-audio")flag=&options.no_audio;
            else if(name=="--no-bezel")flag=&options.no_bezel;
            else if(name=="--prepare-ahead")flag=&options.prepare_ahead;
            else if(name=="--worker-affinity")flag=&options.worker_affinity;
            else if(name=="--grab-mouse")flag=&options.grab_mouse;
            else if(name=="--background-input")flag=&options.background_input;
            else if(name=="--list-drivers")flag=&options.list_drivers;
            else if(name=="--list-devices")flag=&options.list_devices;
            else if(name=="--test-inputs")flag=&options.test_inputs;
            else if(name=="--help")flag=&options.help;
            else if(name=="--steering-invert")flag=&options.steering.invert;
            if(!flag || (setting!="on" && setting!="off"))throw std::invalid_argument("Invalid boolean switch: "+arg);
            *flag=setting=="on";
        }
        else if(arg=="--help" || arg=="-h" || arg=="/?") options.help=true;
        else if(arg=="--assets") options.assets=utf8_path(value());
        else if(arg=="--rf-media") options.rf_media=utf8_path(value());
        else if(arg=="--rf-replay") options.rf_replay=utf8_path(value());
        else if(arg=="--rf-record") options.rf_record=utf8_path(value());
        else if(arg=="--rf-metrics") options.rf_metrics=utf8_path(value());
        else if(arg=="--rf-warmup") options.rf_warmup=number(value(),0,10000000,arg);
        else if(arg=="--nvram") {options.nvram=utf8_path(value());options.nvram_explicit=true;}
        else if(arg=="--startup-cache") options.startup_cache=true;
        else if(arg=="--real-time-startup") options.real_time_startup=true;
        else if(arg=="--no-save") options.no_save=true;
        else if(arg=="--video-driver") options.video_driver=value();
        else if(arg=="--renderer") options.renderer=value();
        else if(arg=="--audio-driver") options.audio_driver=value();
        else if(arg=="--audio-device") options.audio_device=value();
        else if(arg=="--display") options.display=int(number(value(),0,63,arg));
        else if(arg=="--drm-device") options.drm_device=int(number(value(),0,63,arg));
        else if(arg=="--size") {
            const auto text=value();const auto split=text.find('x');
            if(split==std::string::npos)throw std::invalid_argument("--size: expected WIDTHxHEIGHT");
            options.width=int(number(text.substr(0,split),64,16384,arg));
            options.height=int(number(text.substr(split+1),64,16384,arg));
        } else if(arg=="--fullscreen") {
            options.fullscreen=value();
            if(options.fullscreen!="off" && options.fullscreen!="desktop" && options.fullscreen!="exclusive")
                throw std::invalid_argument("--fullscreen: expected off, desktop or exclusive");
        } else if(arg=="--scale") {
            options.scale=value();
            if(options.scale!="nearest" && options.scale!="linear")
                throw std::invalid_argument("--scale: expected nearest or linear");
        } else if(arg=="--vsync") {
            const auto text=value();
            if(text!="on" && text!="off")throw std::invalid_argument("--vsync: expected on or off");
            options.vsync=text=="on";
        } else if(arg=="--integer-scale") options.integer_scale=true;
        else if(arg=="--no-audio") options.no_audio=true;
        else if(arg=="--no-bezel") options.no_bezel=true;
        else if(arg=="--prepare-ahead") options.prepare_ahead=true;
        else if(arg=="--worker-affinity") options.worker_affinity=true;
        else if(arg=="--grab-mouse") options.grab_mouse=true;
        else if(arg=="--background-input") options.background_input=true;
        else if(arg=="--list-drivers") options.list_drivers=true;
        else if(arg=="--list-devices") options.list_devices=true;
        else if(arg=="--test-inputs") options.test_inputs=true;
        else if(arg=="--frames") options.frames=number(value(),0,10000000,arg);
        else if(arg=="--steering-axis") options.steering_axis=value();
        else if(arg=="--throttle-axis") options.throttle_axis=value();
        else if(arg=="--drive-axis") options.drive_axis=value();
        else if(arg=="--drive-calibration") {
            const auto points=calibration(value(),3);
            options.drive.forward=points[0];options.drive.center=points[1];options.drive.back=points[2];
        } else if(arg=="--brake-threshold") {
            const auto text=value();std::size_t end=0;options.drive.brake_threshold=std::stof(text,&end);
            if(end!=text.size())throw std::invalid_argument("Invalid brake threshold");
        }
        else if(arg=="--steering-calibration") {
            const auto points=calibration(value(),3);
            options.steering.minimum=points[0];options.steering.center=points[1];options.steering.maximum=points[2];
        } else if(arg=="--throttle-calibration") {
            const auto points=calibration(value(),2);options.throttle.released=points[0];options.throttle.full=points[1];
        } else if(arg=="--steering-invert") options.steering.invert=true;
        else if(arg=="--steering-deadzone") {
            const auto text=value();std::size_t end=0;options.steering.deadzone=std::stof(text,&end);
            if(end!=text.size())throw std::invalid_argument("Invalid steering deadzone");
        }
        else if(arg=="--audio-buffer-samples") {
            options.audio_samples=number(value(),128,4096,arg);
            if(options.audio_samples&(options.audio_samples-1))
                throw std::invalid_argument("--audio-buffer-samples: expected a power of two");
        } else if(arg=="--audio-queue-ms") options.audio_queue_ms=number(value(),20,500,arg);
        else if(arg=="--mouse-threshold") options.mouse_threshold=int(number(value(),1,10000,arg));
        else if(arg=="--axis-threshold") {
            const auto text=value();std::size_t end=0;
            options.axis_threshold=std::stof(text,&end);
            if(end!=text.size() || !std::isfinite(options.axis_threshold) ||
               options.axis_threshold<=0 || options.axis_threshold>1)
                throw std::invalid_argument("--axis-threshold: expected 0 < threshold <= 1");
        } else if(arg=="--joystick") {
            const auto entry=assignment(value(),arg);
            std::erase_if(options.joysticks,[&](const auto& item){return item.first==entry.first;});
            options.joysticks.push_back(entry);
        }
        else if(arg=="--bind") options.bindings.push_back(assignment(value(),arg));
        else if(!arg.empty() && arg[0]!='-' && options.assets.empty()) options.assets=utf8_path(arg);
        else throw std::invalid_argument("Unknown argument: "+arg);
    }
}
namespace {
std::string trim(std::string text) {
    const auto begin=text.find_first_not_of(" \t\r\n");
    if(begin==std::string::npos)return {};
    return text.substr(begin,text.find_last_not_of(" \t\r\n")-begin+1);
}
const std::set<std::string> switches{"startup-cache","real-time-startup","no-save","integer-scale","no-audio","no-bezel","grab-mouse","prepare-ahead","worker-affinity",
    "background-input","list-drivers","list-devices","test-inputs","help","steering-invert"
#if SR_DIAGNOSTICS
    ,"presentation-check","media-check","no-inhibition"
#endif
    };
}
ArgumentLayers read_arguments(const std::vector<std::string>& args) {
    ArgumentLayers layers;
    // Explicit help is an unconditional inspection request, even with a broken
    // config or other invalid arguments. Do not touch the filesystem first.
    if(std::any_of(args.begin(),args.end(),[](const auto& arg) {
        return arg=="--help" || arg=="-h" || arg=="/?" || arg=="--help=on";
    })) {layers.cli={"--help"};return layers;}
    std::filesystem::path config="starrider.conf";
    bool explicit_config=false,disabled=false;
    auto& cli=layers.cli;
    // Choose the file before applying any settings, regardless of CLI order.
    for(std::size_t i=0;i<args.size();++i) {
        if(args[i]=="--config") {
            if(++i==args.size())throw std::invalid_argument("Missing value for --config");
            config=utf8_path(args[i]);explicit_config=true;disabled=false;
        } else if(args[i]=="--no-config")disabled=true;
        else {
            cli.push_back(args[i]);
            const auto& arg=args[i];
            // Values may themselves look like switches (device/path names).
            if(arg.starts_with("--") && arg.find('=')==std::string::npos &&
               !switches.contains(arg.substr(2)) && i+1<args.size())
                cli.push_back(args[++i]);
        }
    }
    if(!disabled && (explicit_config || std::filesystem::exists(config))) {
        std::ifstream file(config);
        if(!file)throw std::invalid_argument("Cannot read config: "+config.string());
        std::string line;unsigned line_number=0;
        while(std::getline(file,line)) {
            ++line_number;
            if(line_number==1 && line.starts_with("\xef\xbb\xbf"))line.erase(0,3);
            line=trim(line);
            if(line.empty() || line.front()=='#')continue;
            try {
                const auto [name,raw]=assignment(line,"config");
                const auto key=trim(name),setting=trim(raw);
                if(key=="config" || key=="no-config")throw std::invalid_argument("Nested config selection is not supported");
                const auto origin=config.string()+":"+std::to_string(line_number)+": ";
                layers.origins.push_back(origin);
                if(switches.contains(key))layers.config.push_back("--"+key+"="+setting);
                else {layers.config.push_back("--"+key);layers.config.push_back(setting);layers.origins.push_back(origin);}
            } catch(const std::exception& error) {
                throw std::invalid_argument(config.string()+":"+std::to_string(line_number)+": "+error.what());
            }
        }
        if(file.bad())throw std::invalid_argument("Error reading config: "+config.string());
    }
    return layers;
}
Options parse_layers(const ArgumentLayers& layers,Options options,bool require_assets) {
    for(std::size_t i=0;i<layers.config.size();++i) {
        const auto start=i;
        std::vector<std::string> entry{layers.config[i]};
        if(layers.config[i].find('=')==std::string::npos && i+1<layers.config.size())entry.push_back(layers.config[++i]);
        try {apply_options(options,entry);}
        catch(const std::exception& error) {
            throw std::invalid_argument((start<layers.origins.size() ? layers.origins[start] : "config: ")+error.what());
        }
    }
    const auto& cli=layers.cli;
    // CLI replaces all config alternatives for each named action/device it mentions.
    for(std::size_t i=0;i+1<cli.size();++i) {
        if(cli[i]=="--bind" || cli[i]=="--joystick") {
            const auto [name,setting]=assignment(cli[i+1],cli[i]);
            auto& entries=cli[i]=="--bind" ? options.bindings : options.joysticks;
            std::erase_if(entries,[&](const auto& item){return item.first==name;});
            ++i;
        }
    }
    // Positional assets override a configured asset directory as --assets does.
    // apply_options only accepts one positional directory in each layer.
    const auto configured_assets=options.assets;options.assets.clear();
    apply_options(options,cli);
    if(options.assets.empty())options.assets=configured_assets;
    options.steering.validate();options.throttle.validate();options.drive.validate();
    if(options.drive_axis!="none" && options.drive_axis!="auto" && options.throttle_axis!="none")
        throw std::invalid_argument("Select combined --drive-axis or separate --throttle-axis, not both");
    if(options.video_driver=="none" && !options.test_inputs && !options.list_devices && !options.help && !options.list_drivers)
        throw std::invalid_argument("--video-driver none is only for --test-inputs or --list-devices");
    if(!options.help && !options.list_drivers && !options.list_devices && !options.test_inputs && require_assets && options.assets.empty())
        throw std::invalid_argument("Asset directory required; use --help");
    if(options.audio_queue_ms*48 < options.audio_samples*2)
        throw std::invalid_argument("Audio queue must hold at least two device buffers");
    if(options.nvram.empty()) {
#ifdef _WIN32
        options.nvram=options.assets/"NVRAM-modern.bin";
#else
        const char* state=std::getenv("XDG_STATE_HOME");
        const char* home=std::getenv("HOME");
        if(state && *state) options.nvram=std::filesystem::path(state)/"starrider/NVRAM-modern.bin";
        else if(home && *home) options.nvram=std::filesystem::path(home)/".local/state/starrider/NVRAM-modern.bin";
        else if(!options.no_save && !options.help && !options.list_drivers && !options.list_devices && !options.test_inputs)
            throw std::invalid_argument("Set --nvram or HOME/XDG_STATE_HOME, or use --no-save");
#endif
    }
    return options;
}
Options parse_options(const std::vector<std::string>& args) {return parse_layers(read_arguments(args));}
std::string usage() {
    return R"(Usage: starrider [ASSETS | --assets DIRECTORY] [options]

Help and configuration:
  --help, -h, /?             Print options and exit immediately (ignores other arguments/config)
  --assets DIRECTORY         Game assets; also accepted as positional ASSETS
  --config FILE              Read KEY = VALUE settings (default ./starrider.conf)
  --no-config                Skip config loading; CLI settings always override config
                             Boolean switches also accept =on or =off

Display (SDL):
  --video-driver auto|wayland|x11|kmsdrm|...  SDL video backend (auto preserves SDL environment)
                             none: console-only device/input inspection
  --renderer auto|opengles2|opengl|software|...  SDL renderer
  --display INDEX             SDL display index from --list-devices
  --drm-device INDEX          KMS/DRM card index (without an active compositor)
  --fullscreen off|desktop|exclusive  (default desktop)
  --size WIDTHxHEIGHT         Window size, or exclusive fullscreen mode
  --vsync on|off              Default on; emulation keeps 60000/1001 Hz cadence
  --scale nearest|linear      Default nearest; preserve 4:3 display aspect ratio
  --integer-scale             Restrict scaling to integer factors

Audio (SDL):
  --audio-driver auto|alsa|pulseaudio|pipewire|...  SDL audio backend
  --audio-device NAME         Exact playback device name from --list-devices
  --audio-buffer-samples N    Device buffer, power of two 128..4096 (default 512)
  --audio-queue-ms N          Bounded producer queue, 20..500 ms (default 64)
  --no-audio                  Decode/mix without opening an audio device

Controls:
  --joystick ALIAS=SELECTOR   Repeatable: auto, none, index:N, guid:GUID[#N],
                             name:NAME[#N], path:/dev/input/by-id/...
  --steering-axis ALIAS:N|none  Absolute 64-position encoder (default default:0)
  --steering-calibration MIN:CENTER:MAX  Raw SDL endpoints (default -32768:0:32767)
  --steering-invert           Reverse steering direction
  --steering-deadzone N       Optional host deadzone, 0 <= N < 1 (default 0)
  --throttle-axis ALIAS:N|none  Absolute 16-position throttle (default none)
  --throttle-calibration RELEASED:FULL  Raw SDL endpoints; reversed endpoints allowed
  --drive-axis auto|ALIAS:N|none  Combined stick throttle/brake (default auto)
                             auto uses the steering device's paired axis (0/1, 2/3, ...)
                             Separate --throttle-axis disables automatic combined mode
  --drive-calibration FORWARD:CENTER:BACK  Default -32768:0:32767; reverse for inversion
  --brake-threshold FRACTION  Backward travel for first brake stage (default 0.35; full at max(0.9, threshold))
  --bind ACTION=SOURCE[&SOURCE...]  Repeat for alternative bindings
                             key:NAME, button:ALIAS:N, axis:ALIAS:N:neg|pos,
                             hat:ALIAS:N:up|down|left|right, mouse:N,
                             mouse-x:neg|pos, mouse-y:neg|pos, or none
                             Prefix a source with ! to require it released
                             ACTION: left/right/up/down/turbo/start1/start2/
                             coin/test/advance/reset/quit/bezel/volume-up/volume-down
  --axis-threshold FRACTION   Digital direction threshold (default 0.35)
  --mouse-threshold N         Relative motion threshold per field (default 1)
  --grab-mouse                Capture relative mouse/spinner movement
  --background-input          Explicitly allow controls without window focus

Indexed LaserDisc media:
  --rf-media FILE            Indexed 720x524 MP4; requires GL/GLES
  --deinterlace_mode matched-weave|rolling-weave  Default: matched-weave
  --rolling_gain 0.0-1.0     Retained-field gain in rolling weave (default 0.8)
  --adaptive_fade true|false Restore retained-field brightness after settling (default false)
  --rf-record FILE           Record control inputs from a cold start

State and startup:
  --nvram FILE               Persistent state (default XDG_STATE_HOME or HOME)
  --no-save                   Do not write NVRAM on exit
  --startup-cache[=on|off]    Restore cached success milestone (default on)
  --real-time-startup[=on|off]  Pace startup at emulated speed (default off)

Scheduling (SDL):
  --prepare-ahead[=on|off]   Preparation worker, one extra field of lookahead (default off)
  --worker-affinity[=on|off] Separate board CPU when 4+ CPUs are allowed (default on)

Inspection:
  --foreground-filter on|off Gaussian foreground softening (default on)
  --foreground-sigma-x N     Horizontal spread in foreground pixels, 0..0.8 (default 0.32)
  --foreground-sigma-y N     Vertical spread in foreground pixels, 0..0.8 (default 0.16)
  --no-bezel                  Hide the cabinet bezel (F1 toggles it at runtime)
  --frames N                  Exit after N fields/samples (normal default unlimited)
  --list-drivers              List compiled SDL video/audio/render backends
  --list-devices              List displays, playback devices, joysticks and GUIDs
  --test-inputs               Inspect live bindings without ROMs or media
  Full reference: docs/OPTIONS.md (including config syntax and host differences).
)"
#if SR_DIAGNOSTICS
    R"(Debug only:
)"
#endif
    ;
}
} // namespace sr::linux_host
