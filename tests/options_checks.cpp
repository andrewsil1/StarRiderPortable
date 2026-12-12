#include "linux_options.hpp"
#include "windows_options.hpp"
#include <fstream>
#include <chrono>
#include <iostream>
#include <stdexcept>
namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
struct TemporaryConfig {
    std::filesystem::path original=std::filesystem::current_path();
    std::filesystem::path directory=std::filesystem::temp_directory_path()/
        ("starrider-options-"+std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::path path=directory/"starrider.conf";
    TemporaryConfig() {if(!std::filesystem::create_directory(directory))throw std::runtime_error("Cannot create isolated config test directory");}
    ~TemporaryConfig() {std::error_code error;std::filesystem::current_path(original,error);
        std::filesystem::remove(path,error);std::filesystem::remove(directory,error);}
    void write(const std::string& text) {std::ofstream file(path);file<<text;}
};
}
int main(int argc,char** argv) {
    try {
        using sr::linux_host::parse_options;
        require(argc==4,"Pass SDL, cabinet and Windows config paths");
        {
            TemporaryConfig broken;
            broken.write("not valid config\n");
            std::filesystem::current_path(broken.directory);
            for(bool windows:{false,true}) {
                const auto parse=[&](std::vector<std::string> args) {
                    return windows?sr::windows_host::parse_options(args).runtime:parse_options(args);
                };
                for(const auto* help:{"--help","-h","/?","--help=on"}) {
                    require(parse({help}).help,"Help bypasses malformed automatic config");
                    require(parse({"--config","missing.conf","--unknown",help}).help,"Help bypasses missing config and invalid args");
                    require(parse({help,"--config"}).help,"Help bypasses incomplete arguments");
                }
                require(!parse({"--no-config","--test-inputs","--help=off"}).help,"Help off is not an early-exit request");
            }
        }
        auto defaults=parse_options({"--config",argv[1],"--test-inputs"});
        require(defaults.width==640 && defaults.height==480,"Default 4:3 window size");
        require(!defaults.prepare_ahead && defaults.worker_affinity,"Linux pipeline defaults");
        require(!defaults.real_time_startup,"Fast startup is the default");
        require(defaults.startup_cache,"Startup cache is the default");
        {
            using sr::DeinterlaceMode;
            TemporaryConfig config;
            config.write("deinterlace_mode = rolling-weave\nrolling_gain = 0.25\nadaptive_fade = true\n");
            for(bool windows:{false,true}) {
                const auto parse=[&](std::vector<std::string> args) {
                    return windows ? sr::windows_host::parse_options(args).runtime : parse_options(args);
                };
                const auto implicit=parse({"--no-config","--test-inputs"}).deinterlace;
                require(implicit.mode==DeinterlaceMode::matched_weave && implicit.rolling_gain==0.8f &&
                        !implicit.adaptive_fade,"Deinterlace defaults");
                const auto configured=parse({"--config",config.path.string(),"--test-inputs"}).deinterlace;
                require(configured.mode==DeinterlaceMode::rolling_weave && configured.rolling_gain==0.25f &&
                        configured.adaptive_fade,"Deinterlace config values");
                const auto overridden=parse({"--config",config.path.string(),"--deinterlace_mode=matched-weave",
                                             "--rolling_gain","0","--adaptive_fade=false","--test-inputs"}).deinterlace;
                require(overridden.mode==DeinterlaceMode::matched_weave && overridden.rolling_gain==0.f &&
                        !overridden.adaptive_fade,"Deinterlace CLI overrides config");
                for(const auto* invalid:{"--deinterlace_mode=bob","--rolling_gain=-0.01","--rolling_gain=1.01",
                                        "--rolling_gain=nan","--rolling_gain=0.5x","--adaptive_fade=on","--adaptive_fade"}) {
                    bool rejected=false;
                    try {parse({"--no-config","--test-inputs",invalid});}
                    catch(const std::invalid_argument&) {rejected=true;}
                    require(rejected,"Invalid deinterlace option accepted");
                }
            }
        }
        {
            TemporaryConfig config;
            config.write("foreground-filter = off\nforeground-sigma-x = 0.8\nforeground-sigma-y = 0\n");
            for(bool windows:{false,true}) {
                const auto parse=[&](std::vector<std::string> args) {
                    return (windows ? sr::windows_host::parse_options(args).runtime : parse_options(args)).foreground;
                };
                require(parse({"--no-config","--test-inputs"})==sr::ForegroundFilter{true,.32f,.16f},
                        "Foreground filter defaults");
                require(parse({"--config",config.path.string(),"--test-inputs"})==sr::ForegroundFilter{false,.8f,0},
                        "Foreground filter config");
                require(parse({"--config",config.path.string(),"--foreground-filter","on",
                               "--foreground-sigma-y=.5","--test-inputs"})==sr::ForegroundFilter{true,.8f,.5f},
                        "CLI overrides selected foreground settings");
                for(const auto* invalid:{"--foreground-filter=yes","--foreground-sigma-x=-0.1",
                        "--foreground-sigma-y=0.81","--foreground-sigma-x=nan","--foreground-sigma-y=inf",
                        "--foreground-sigma-x=0.2x","--foreground-sigma-y"}) {
                    bool rejected=false;
                    try {parse({"--no-config","--test-inputs",invalid});}
                    catch(const std::invalid_argument&) {rejected=true;}
                    require(rejected,"Invalid foreground option accepted");
                }
            }
        }
        require(!parse_options({"--no-config","--test-inputs","--startup-cache=off"}).startup_cache,"Disable startup cache");
        require(parse_options({"--no-config","--test-inputs","--real-time-startup"}).real_time_startup,"Real-time startup CLI");
        require(sr::windows_host::parse_options({"--no-config","--test-inputs","--real-time-startup","--frames","3"}).runtime.real_time_startup,"Windows real-time startup flag preserves following option");
        {
            TemporaryConfig startup_config;
            startup_config.write("real-time-startup = on\nstartup-cache = off\n");
            for(bool windows:{false,true}) {
                const auto parse=[&](std::vector<std::string> args) {
                    return windows ? sr::windows_host::parse_options(args).runtime : parse_options(args);
                };
                require(parse({"--config",startup_config.path.string(),"--test-inputs"}).real_time_startup,"Startup config on");
                require(!parse({"--config",startup_config.path.string(),"--test-inputs"}).startup_cache,"Startup cache config off");
                require(parse({"--config",startup_config.path.string(),"--test-inputs","--startup-cache=on"}).startup_cache,"Startup cache CLI override");
                require(!parse({"--config",startup_config.path.string(),"--test-inputs","--real-time-startup=off"}).real_time_startup,"Startup CLI overrides config");
            }
        }
        auto serial=parse_options({"--no-config","--test-inputs","--prepare-ahead=off","--worker-affinity=off"});
        require(!serial.prepare_ahead && !serial.worker_affinity,"Linux pipeline CLI disable");
        {
            TemporaryConfig pipeline_config;
            pipeline_config.write("prepare-ahead = off\nworker-affinity = off\n");
            auto configured=parse_options({"--config",pipeline_config.path.string(),"--test-inputs"});
            require(!configured.prepare_ahead && !configured.worker_affinity,"Linux pipeline config disable");
            configured=parse_options({"--config",pipeline_config.path.string(),"--test-inputs","--prepare-ahead=on","--worker-affinity=on"});
            require(configured.prepare_ahead && configured.worker_affinity,"Linux pipeline CLI overrides config");
        }
        for(const auto* flag:{"--prepare-ahead=on","--worker-affinity=on"}) {
            bool rejected=false;try{sr::windows_host::parse_options({"--no-config","--test-inputs",flag});}
            catch(const std::invalid_argument&){rejected=true;}
            require(rejected,"Windows accepted a Linux-only pipeline option");
        }
        require(defaults.video_driver=="auto" && defaults.bindings.empty() && defaults.frames==0,"Commented template preserves defaults");
        auto batocera=parse_options({"--config",argv[2],"--test-inputs"});
        require(batocera.joysticks.empty() && batocera.bindings.empty() &&
                batocera.steering_axis==defaults.steering_axis && batocera.throttle_axis==defaults.throttle_axis &&
                batocera.drive_axis==defaults.drive_axis,"Batocera sample uses standard controls");
        require(batocera.fullscreen=="desktop" && batocera.video_driver=="wayland" &&
                batocera.renderer=="opengles2","Batocera sample display settings");
        auto windows=sr::windows_host::parse_options({"--config",argv[3],"--test-inputs"});
        require(windows.runtime.steering_axis=="none" && windows.runtime.drive_axis=="none" && windows.runtime.bindings.empty(),"Windows commented template preserves keyboard defaults");
        require(windows.runtime.fullscreen=="desktop","Windows template defaults to borderless desktop fullscreen");
        require(sr::windows_host::parse_options({"--no-config","--test-inputs"}).runtime.fullscreen=="desktop","Windows no-config fullscreen default");
        require(defaults.fullscreen=="desktop","SDL template defaults to desktop fullscreen");
        require(parse_options({"--no-config","--test-inputs"}).fullscreen=="desktop","SDL no-config fullscreen default");
        require(sr::windows_host::parse_options({"--no-config","--test-inputs","--fullscreen","off"}).runtime.fullscreen=="off","Windows explicit windowed override");
        {
            TemporaryConfig display_config;
            display_config.write("fullscreen = off\n");
            require(parse_options({"--config",display_config.path.string(),"--test-inputs"}).fullscreen=="off","SDL configured windowed override");
            require(sr::windows_host::parse_options({"--config",display_config.path.string(),"--test-inputs"}).runtime.fullscreen=="off","Windows configured windowed override");
            require(sr::windows_host::parse_options({"--config",display_config.path.string(),"--test-inputs","--fullscreen","desktop"}).runtime.fullscreen=="desktop","Windows CLI fullscreen overrides config");
        }
        TemporaryConfig config;
#if SR_DIAGNOSTICS
        config.write("presentation-check = on\n");
        require(sr::windows_host::parse_options({"--config",config.path.string()}).presentation_check,
                "Configured Windows renderer check");
        require(!sr::windows_host::parse_options({"--config",config.path.string(),
                "--presentation-check=off","--test-inputs"}).presentation_check,"Disable configured renderer check");
#endif
        config.write("\xef\xbb\xbf# comment\r\n assets = configured assets\nno-save = on\nno-audio = on\n"
            "vsync = off\nsteering-invert = on\nframes = 5\n"
            "joystick = stick=name:Device#2\nbind = turbo=key:A\nbind = turbo=key:B\nbind = coin=key:C\n");
        const auto path=config.path.string();
        std::filesystem::current_path(config.directory);
        auto automatic=parse_options({"--test-inputs"});
        require(automatic.no_audio && automatic.assets=="configured assets","Automatic working-directory config");
        automatic=parse_options({"--test-inputs","--no-config"});
        require(!automatic.no_audio && automatic.assets.empty(),"Skip automatic config");
        bool missing=false;try{parse_options({"--test-inputs","--config","missing.conf"});}catch(const std::exception&){missing=true;}
        require(missing,"Explicit missing config must fail");
        std::filesystem::current_path(config.original);
        auto options=parse_options({"--config",path,"--test-inputs"});
        require(options.assets=="configured assets" && options.no_save && options.no_audio && !options.vsync,"Config scalar/boolean values");
        require(options.joysticks.at(0).second=="name:Device#2" && options.bindings.size()==3,"Literal # and repeat bindings");
        options=parse_options({"cli assets","--no-save=off","--no-audio=off","--steering-invert=off","--frames","0",
            "--vsync","on","--bind","turbo=key:X","--bind","turbo=key:Y","--joystick","stick=none","--test-inputs","--config",path});
        require(options.assets=="cli assets" && !options.no_save && !options.no_audio && !options.steering.invert && options.vsync && !options.frames,"CLI precedence and reverse booleans");
        require(options.bindings.size()==3 && options.bindings[0].first=="coin" && options.bindings[1].second=="key:X" && options.bindings[2].second=="key:Y","CLI replaces action alternatives, retaining other actions");
        require(options.joysticks.size()==1 && options.joysticks[0].second=="none","CLI replaces joystick alias");
        options=parse_options({"--config",path,"--no-config","--test-inputs"});
        require(options.assets.empty() && !options.no_audio && options.bindings.empty(),"Disable config");
        config.write("# comment\nunknown = setting\n");
        bool rejected=false;
        try {parse_options({"--config",path,"--test-inputs"});}
        catch(const std::exception& error) {rejected=std::string(error.what()).find(path+":2:")!=std::string::npos;}
        require(rejected,"Config errors need filename and line number");
        for(const auto& text:{"config = other.conf\n","no-audio = maybe\n","steering-deadzone = nan\n","frames = -1\n","missing assignment\n"}) {
            config.write(text);rejected=false;
            try {parse_options({"--config",path,"--test-inputs"});}catch(const std::exception&){rejected=true;}
            require(rejected,"Invalid config accepted");
        }
        config.write("drive-calibration = -100:200:100\n");
        options=parse_options({"--config",path,"--test-inputs","--drive-calibration","-32768:0:32767"});
        require(options.drive.center==0,"Validate final merged calibration, allowing CLI correction");
        std::cout<<"Config parsing, CLI overrides, bindings, booleans and invalid-input checks passed\n";
    }catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
