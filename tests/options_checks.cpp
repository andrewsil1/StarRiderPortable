#include "linux_options.hpp"
#include "windows_options.hpp"
#include <fstream>
#include <algorithm>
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
        require(defaults.video_filter==sr::VideoFilter::automatic,"Automatic video filter is the default");
        require(sr::default_video_filter(true,false)==sr::VideoFilter::cubic &&
                sr::default_video_filter(true,true)==sr::VideoFilter::cubic &&
                sr::default_video_filter(false,false)==sr::VideoFilter::cubic &&
                sr::default_video_filter(false,true)==sr::VideoFilter::bilinear,"Platform auto filter policy");
        require(sr::resolve_video_filter(sr::VideoFilter::cubic)==sr::VideoFilter::cubic &&
                sr::resolve_video_filter(sr::VideoFilter::bilinear)==sr::VideoFilter::bilinear,"Explicit filters bypass auto policy");
        {
            TemporaryConfig display_filter;
            display_filter.write("video-filter = bilinear\n");
            for(bool windows:{false,true}) {
                const auto parse=[&](std::vector<std::string> args) {
                    return windows?sr::windows_host::parse_options(args).runtime:parse_options(args);
                };
                require(parse({"--config",display_filter.path.string(),"--test-inputs"}).video_filter==sr::VideoFilter::bilinear,"Configured bilinear on both hosts");
                require(parse({"--config",display_filter.path.string(),"--test-inputs","--video-filter","cubic"}).video_filter==sr::VideoFilter::cubic,"CLI cubic overrides configured bilinear");
                require(parse({"--no-config","--test-inputs","--video-filter","auto"}).video_filter==sr::VideoFilter::automatic,"Explicit auto on both hosts");
                require(parse({"--config",display_filter.path.string(),"--test-inputs","--video-filter","none"}).video_filter==sr::VideoFilter::none,"CLI none overrides filtering on both hosts");
                bool rejected=false;try{parse({"--no-config","--test-inputs","--video-filter","nearest"});}
                catch(const std::invalid_argument&){rejected=true;}
                require(rejected,"Unknown disc filter rejected");
            }
        }
        require(sr::resolve_video_filter(sr::VideoFilter::none)==sr::VideoFilter::none &&
                sr::disc_sampling_mode(sr::VideoFilter::none)==sr::DiscSampling::current,"None preserves the original CPU nearest path");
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
        auto cabinet=parse_options({"--config",argv[2],"--test-inputs"});
        require(cabinet.joysticks.size()==4 && cabinet.steering_axis=="stick:0" && cabinet.drive_axis=="stick:1","Cabinet device/axis profile");
        const auto binding=[&](const std::string& action,const std::string& expression) {
            return std::find(cabinet.bindings.begin(),cabinet.bindings.end(),std::pair{action,expression})!=cabinet.bindings.end();
        };
        require(binding("turbo","hat:panel:0:left") && binding("turbo","button:panel:1"),"Both cabinet green buttons");
        require(binding("coin","button:panel2:0") && binding("start1","button:panel:7") && binding("start2","button:panel:6"),"Native cabinet coin/start inputs");
        require(binding("quit","button:panel:3") && binding("test","button:panel:4") && binding("advance","button:panel:5"),"Native shifted exit/service/advance outputs");
        auto windows=sr::windows_host::parse_options({"--config",argv[3],"--test-inputs"});
        require(windows.runtime.steering_axis=="none" && windows.runtime.drive_axis=="none" && windows.runtime.bindings.empty(),"Windows commented template preserves keyboard defaults");
        require(windows.runtime.fullscreen=="desktop","Windows template defaults to borderless desktop fullscreen");
        require(sr::windows_host::parse_options({"--no-config","--test-inputs"}).runtime.fullscreen=="desktop","Windows no-config fullscreen default");
        require(defaults.fullscreen=="off","SDL windowed default remains unchanged");
        require(sr::windows_host::parse_options({"--no-config","--test-inputs","--fullscreen","off"}).runtime.fullscreen=="off","Windows explicit windowed override");
        {
            TemporaryConfig display_config;
            display_config.write("fullscreen = off\n");
            require(sr::windows_host::parse_options({"--config",display_config.path.string(),"--test-inputs"}).runtime.fullscreen=="off","Windows configured windowed override");
            require(sr::windows_host::parse_options({"--config",display_config.path.string(),"--test-inputs","--fullscreen","desktop"}).runtime.fullscreen=="desktop","Windows CLI fullscreen overrides config");
        }
        TemporaryConfig config;
#if SR_DIAGNOSTICS
        config.write("assets = configured assets\nheadless = 15000\n");
        windows=sr::windows_host::parse_options({"--config",config.path.string(),"--trace","override.csv","--no-save"});
        require(windows.legacy==std::vector<std::string>{"configured assets","--trace","override.csv"} && windows.runtime.no_save,"Windows diagnostic CLI mode overrides config");
        config.write("assets = configured assets\nno-inhibition = on\n");
        windows=sr::windows_host::parse_options({"--config",config.path.string(),"--no-inhibition=off"});
        require(windows.legacy==std::vector<std::string>{"configured assets"},"Disable configured diagnostic boolean");
        config.write("assets = configured assets\nplayback-check = trace.csv\nstart-field = 7000\n");
        windows=sr::windows_host::parse_options({"--config",config.path.string(),"--start-field","6000"});
        require(windows.legacy==std::vector<std::string>{"configured assets","--playback-check","trace.csv","--start-field","6000"},"Windows playback supplement override");
        windows=sr::windows_host::parse_options({"--config",config.path.string(),"--recorded-inputs","inputs.bin"});
        require(windows.legacy==std::vector<std::string>{"configured assets","--playback-check","trace.csv","--recorded-inputs","inputs.bin"},"CLI chooses alternative playback supplement");
#else
        config.write("assets = configured assets\nheadless = 15000\n");
        bool diagnostic_rejected=false;try{sr::windows_host::parse_options({"--config",config.path.string()});}catch(const std::exception&){diagnostic_rejected=true;}
        require(diagnostic_rejected,"Release rejects configured diagnostic mode");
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
