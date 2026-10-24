#include "sdl_host.hpp"
#include "output_volume.hpp"
#include <iostream>
#include <cstdlib>
#include <stdexcept>
namespace {
void require(bool value,const char* message) {if(!value)throw std::runtime_error(message);}
void focus(SDL_Window* window,Uint8 event) {
    SDL_Event e{};e.type=SDL_WINDOWEVENT;e.window.windowID=SDL_GetWindowID(window);e.window.event=event;SDL_PushEvent(&e);
}
void key(SDL_Window* window,SDL_Scancode code,bool down) {
    SDL_Event e{};e.type=down ? SDL_KEYDOWN : SDL_KEYUP;e.key.windowID=SDL_GetWindowID(window);e.key.keysym.scancode=code;SDL_PushEvent(&e);
}
void audio_check(const sr::linux_host::Options& options) {
    const std::array<short,6> source{-32768,-10001,-1,0,10001,32767};
    std::array<short,6> scaled{};
    sr::linux_host::attenuate_output(source,scaled,100);require(scaled==source,"Unity gain must be exact");
    sr::linux_host::attenuate_output(source,scaled,50);
    require(scaled==std::array<short,6>{-16384,-5000,0,0,5000,16383},"Signed stereo attenuation");
    sr::linux_host::attenuate_output(source,scaled,0);
    require(scaled==std::array<short,6>{},"Mute must silence every sample");
    sr::linux_host::attenuate_output(source,scaled,101);require(scaled==source,"Gain must not amplify");
    auto audio=sr::linux_host::make_sdl_audio(options);std::vector<short> block(1602,0);
    for(unsigned volume:{100u,50u,0u,105u}) {audio->set_volume(volume);audio->submit(block);}
    audio->drain();audio->silence();audio->submit(block);audio->drain();
}
}
int main(int argc,char** argv) {
    try {
        using namespace sr::linux_host;
        const auto parse_options=[](std::vector<std::string> args) {
            args.insert(args.begin(),"--no-config");return sr::linux_host::parse_options(args);
        };
        const bool input_only=argc==2 && std::string(argv[1])=="--input-only";
        const bool audio_only=argc==2 && std::string(argv[1])=="--audio-only";
        if(argc!=1 && !input_only && !audio_only)throw std::invalid_argument("Expected --input-only, --audio-only or no arguments");
        auto options=parse_options({"--test-inputs","--renderer","software","--vsync","off",
            "--steering-axis","wheel:0","--throttle-axis","wheel:1","--joystick","wheel=index:0",
            "--throttle-calibration","32767:-32768","--bind","coin=button:wheel:2&button:wheel:3",
            "--bind","up=hat:wheel:0:up"});
        require(options.throttle.position(-32768)==15,"Pedal CLI calibration");
        for(const auto& args:std::vector<std::vector<std::string>>{
            {"--test-inputs","--steering-calibration","0:0:1"},
            {"--test-inputs","--steering-deadzone","nan"},
            {"--test-inputs","--throttle-calibration","1:1"},
            {"--test-inputs","--drive-calibration","-100:200:100"},
            {"--test-inputs","--brake-threshold","nan"},
            {"--test-inputs","--drive-axis","wheel:1","--throttle-axis","wheel:2"},
            {"--test-inputs","--steering-calibration","-32769:0:32767"}}) {
            bool rejected=false;try{parse_options(args);}catch(const std::exception&){rejected=true;}
            require(rejected,"Invalid calibration accepted");
        }
        // test_inputs skips audio initialization; this test exercises it as well.
        options.test_inputs=false;
        if(input_only || audio_only)options.video_driver="none";
        Session session(options);
        if(audio_only) {audio_check(options);std::cout<<"SDL queued audio ownership/drain/reset passed\n";return 0;}
        const int index=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_UNKNOWN,2,16,1);
        if(index<0) {std::cerr<<"Virtual joystick unavailable in this SDL build: "<<SDL_GetError()<<'\n';return 77;}
        options.joysticks[0].second="index:"+std::to_string(index);
        options.joysticks.emplace_back("default","none");
        auto* joystick=SDL_JoystickOpen(index);require(joystick,"Open virtual joystick");
        {
            std::unique_ptr<Video> video;
            if(!input_only)video=std::make_unique<Video>(options);
            if(video) {video->set_vsync(false);video->set_vsync(true);video->set_vsync(options.vsync);}
            options.bindings.emplace_back("volume-up","button:wheel:8");
            options.bindings.emplace_back("volume-down","button:wheel:9");
            Controls controls(video ? video->window() : nullptr,options);
            controls.pump();if(video)focus(video->window(),SDL_WINDOWEVENT_FOCUS_GAINED);controls.pump();
            SDL_JoystickSetVirtualButton(joystick,8,1);controls.sample();
            require(controls.take_volume_change()==5 && controls.take_volume_change()==0,"Volume up press/consume");
            controls.sample();require(controls.take_volume_change()==0,"Volume must not repeat every field");
            SDL_Delay(420);controls.sample();require(controls.take_volume_change()==5,"Held volume repeats");
            SDL_JoystickSetVirtualButton(joystick,9,1);controls.sample();
            require(controls.take_volume_change()==0,"Opposing volume inputs cancel");
            SDL_JoystickSetVirtualButton(joystick,8,0);controls.sample();
            require(controls.take_volume_change()==-5,"Volume down press");
            SDL_JoystickSetVirtualButton(joystick,9,0);controls.sample();
            SDL_JoystickSetVirtualAxis(joystick,0,-32768);SDL_JoystickSetVirtualAxis(joystick,1,32767);
            auto input=controls.sample();require(input.steering_position==0 && input.throttle_position==0,"Absolute initial axis states");
            SDL_JoystickSetVirtualAxis(joystick,0,32767);SDL_JoystickSetVirtualAxis(joystick,1,-32768);
            for(int repeat=0;repeat<20;++repeat) {
                input=controls.sample();require(input.steering_position==63 && input.throttle_position==15,"Held axes must remain absolute");
                require(!input.left && !input.right && !input.up,"Axis must not simulate digital keyboard ramps");
            }
            SDL_JoystickSetVirtualButton(joystick,2,1);input=controls.sample();require(!input.coin,"Incomplete chord must remain released");
            SDL_JoystickSetVirtualButton(joystick,3,1);input=controls.sample();require(input.coin,"Joystick button chord");
            SDL_JoystickSetVirtualButton(joystick,2,0);SDL_JoystickSetVirtualButton(joystick,3,0);
            SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_UP);input=controls.sample();
            require(input.up && input.throttle_position==-1,"Hat binding overrides absolute throttle");
            SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_CENTERED);
            if(video) {
            key(video->window(),SDL_SCANCODE_LEFT,true);controls.pump();input=controls.sample();
            require(input.left && input.steering_position==-1,"Keyboard override of axis");
            key(video->window(),SDL_SCANCODE_LEFT,false);controls.pump();
            focus(video->window(),SDL_WINDOWEVENT_FOCUS_LOST);controls.pump();input=controls.sample();
            require(input.steering_position==32 && input.throttle_position==0 && !input.left,"Lost focus must neutralize absolute axes");
            focus(video->window(),SDL_WINDOWEVENT_FOCUS_GAINED);controls.pump();
            key(video->window(),SDL_SCANCODE_F1,true);controls.pump();controls.sample();
            require(controls.take_bezel_toggle() && !controls.take_bezel_toggle(),"Bezel toggle edge");
            controls.sample();require(!controls.take_bezel_toggle(),"Held bezel key must not repeat");
            std::vector<std::uint32_t> pixels(640*480);
            for(unsigned i=0;i<pixels.size();++i)pixels[i]=0xff000000u|((i*73)&0xffffffu);
            video->present_at(pixels,{},0);
            const auto shown=video->readback();
            require(shown.size()==640*480,"SDL default display is not 640x480");
            for(unsigned y=0;y<480;++y)for(unsigned x=0;x<640;++x)
                require(shown[y*640+x]==pixels[y*640+x],
                        "SDL native 640x480 presentation changed pixels");
            }
            // Arbitrary digital sources drive ramp controls, while a released-source
            // condition separates shifted commands from ordinary gameplay inputs.
            auto mapped_options=options;
            mapped_options.bindings={{"left","button:wheel:0&!button:wheel:1"},
                {"turbo","hat:wheel:0:right"},{"test","button:wheel:0&button:wheel:1"},
                {"up","button:wheel:4"},{"start2","key:A"}};
            Controls mapped(video ? video->window() : nullptr,mapped_options);
            if(video)focus(video->window(),SDL_WINDOWEVENT_FOCUS_GAINED);mapped.pump();
            SDL_JoystickSetVirtualButton(joystick,0,1);input=mapped.sample();
            require(input.left && input.steering_position==-1 && !input.test,"Digital button overrides absolute steering");
            SDL_JoystickSetVirtualButton(joystick,1,1);input=mapped.sample();
            require(!input.left && input.test,"Shift chord suppresses ordinary action via negated condition");
            SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_RIGHT);
            SDL_JoystickSetVirtualButton(joystick,4,1);input=mapped.sample();
            require(input.turbo && input.up && input.throttle_position==-1,"Hat drives turbo; button drives throttle ramp");
            if(video) {
                key(video->window(),SDL_SCANCODE_A,true);mapped.pump();input=mapped.sample();
                require(input.start2,"Arbitrary keyboard binding");
                key(video->window(),SDL_SCANCODE_A,false);mapped.pump();
            }
            SDL_JoystickSetVirtualButton(joystick,0,0);SDL_JoystickSetVirtualButton(joystick,1,0);
            SDL_JoystickSetVirtualButton(joystick,4,0);SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_CENTERED);
            // Exercise the shipped cabinet bindings against two independent virtual
            // I-PAC interfaces; firmware produces these shifted outputs directly.
            const int second_index=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_UNKNOWN,2,16,1);
            require(second_index>=0,"Attach second cabinet interface");
            auto* second=SDL_JoystickOpen(second_index);require(second,"Open second cabinet interface");
            {
                const auto* config_override=std::getenv("STARRIDER_TEST_CONFIG");
                auto cabinet_options=sr::linux_host::parse_options({"--config",config_override ? config_override : STARRIDER_TEST_CONFIG,
                    "--test-inputs","--joystick","stick=index:"+std::to_string(index),
                    "--joystick","panel=index:"+std::to_string(index),
                    "--joystick","panel2=index:"+std::to_string(second_index)});
                Controls cabinet(nullptr,cabinet_options);cabinet.pump();
                SDL_JoystickSetVirtualButton(joystick,8,1);input=cabinet.sample();
                require(cabinet.take_volume_change()==5 && !input.turbo && !input.start1 && !input.coin,"Cabinet shifted green volume only");
                SDL_JoystickSetVirtualButton(joystick,8,0);cabinet.sample();
                SDL_JoystickSetVirtualButton(joystick,9,1);input=cabinet.sample();
                require(cabinet.take_volume_change()==-5 && !input.turbo && !input.start1 && !input.coin,"Cabinet shifted blue volume only");
                SDL_JoystickSetVirtualButton(joystick,9,0);cabinet.sample();
                SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_LEFT);input=cabinet.sample();
                require(input.turbo && !input.coin,"Cabinet P1 green turbo");
                SDL_JoystickSetVirtualHat(joystick,0,SDL_HAT_CENTERED);
                SDL_JoystickSetVirtualButton(joystick,1,1);input=cabinet.sample();
                require(input.turbo,"Cabinet P2 green turbo");
                SDL_JoystickSetVirtualButton(joystick,1,0);
                SDL_JoystickSetVirtualButton(second,0,1);input=cabinet.sample();
                require(input.coin && !input.start1 && !input.start2,"Cabinet native shifted coin excludes starts");
                SDL_JoystickSetVirtualButton(second,0,0);
                SDL_JoystickSetVirtualButton(joystick,7,1);input=cabinet.sample();
                require(input.start1 && !input.start2 && !input.coin,"Cabinet Start 1");
                SDL_JoystickSetVirtualButton(joystick,7,0);
                SDL_JoystickSetVirtualButton(joystick,6,1);input=cabinet.sample();
                require(input.start2 && !input.start1 && !input.coin,"Cabinet Start 2");
                SDL_JoystickSetVirtualButton(joystick,6,0);
                SDL_JoystickSetVirtualButton(joystick,4,1);input=cabinet.sample();
                require(input.test && !input.turbo && !input.start1,"Cabinet shifted service test");
                SDL_JoystickSetVirtualButton(joystick,4,0);
                SDL_JoystickSetVirtualButton(joystick,5,1);input=cabinet.sample();
                require(input.advance && !input.test && !input.turbo,"Cabinet shifted service advance");
                SDL_JoystickSetVirtualButton(joystick,5,0);
                SDL_JoystickSetVirtualButton(joystick,3,1);cabinet.sample();
                require(cabinet.quit_requested(),"Cabinet native shifted exit");
                SDL_JoystickSetVirtualButton(joystick,3,0);
            }
            SDL_JoystickClose(second);SDL_JoystickDetachVirtual(second_index);
            auto combined_options=options;combined_options.throttle_axis="none";
            Controls combined(video ? video->window() : nullptr,combined_options);
            if(video)focus(video->window(),SDL_WINDOWEVENT_FOCUS_GAINED);combined.pump();
            SDL_JoystickSetVirtualAxis(joystick,0,16384);SDL_JoystickSetVirtualAxis(joystick,1,-32768);
            input=combined.sample();require(input.steering_position==48 && input.throttle_position==15 && !input.down,"Forward throttle must follow steering alias's Y axis");
            SDL_JoystickSetVirtualAxis(joystick,1,0);input=combined.sample();
            require(input.steering_position==48 && input.throttle_position==0 && !input.down,"Combined neutral and independent steering");
            SDL_JoystickSetVirtualAxis(joystick,1,8000);input=combined.sample();require(input.brake_position==0 && !input.down && input.throttle_position==0,"Brake threshold tolerance");
            for(const auto [raw,stage]:{std::pair{12000,1},std::pair{22000,2},std::pair{29491,3}}) {
                SDL_JoystickSetVirtualAxis(joystick,1,raw);input=combined.sample();
                require(input.brake_position==stage && !input.down,"SDL preserves analog brake stages");
            }
            SDL_JoystickSetVirtualAxis(joystick,1,-29492);input=combined.sample();
            require(input.throttle_position==15 && input.brake_position==0,"SDL tolerant forward endpoint");
            SDL_JoystickSetVirtualAxis(joystick,1,32767);
            for(int repeat=0;repeat<20;++repeat) {input=combined.sample();require(input.throttle_position==0 && input.brake_position==3 && !input.down,"Held backward stick must only brake");}
            if(video) {
                focus(video->window(),SDL_WINDOWEVENT_FOCUS_LOST);combined.pump();input=combined.sample();
                require(input.throttle_position==0 && input.brake_position==0 && !input.down,"Focus loss must release combined throttle and brake");
            }
            auto disabled_options=combined_options;disabled_options.drive_axis="none";
            Controls disabled(nullptr,disabled_options);input=disabled.sample();
            require(input.throttle_position==-1 && !input.down,"Explicitly disabled combined axis must retain keyboard throttle");
            auto reversed_options=combined_options;reversed_options.drive_axis="wheel:1";
            reversed_options.drive.forward=32767;reversed_options.drive.back=-32768;
            Controls reversed(nullptr,reversed_options);input=reversed.sample();
            require(input.throttle_position==15 && !input.down,"Reversed vertical axis calibration");
            SDL_JoystickDetachVirtual(index);controls.pump();input=controls.sample();
            require(input.steering_position==32 && input.throttle_position==0,"Disconnected absolute device must release");
            input=reversed.sample();require(input.throttle_position==0 && input.brake_position==0 && !input.down,"Disconnect must release combined controls");
        }
        SDL_JoystickClose(joystick);
        audio_check(options);
        std::cout<<(input_only ? "SDL absolute axes, buttons/chords/hats, disconnect and dummy audio passed (no presentation/focus check)\n" :
            "SDL calibrated absolute axes, focus/disconnect, keyboard, presentation and audio passed\n");
    }catch(const std::exception& error) {std::cerr<<error.what()<<'\n';return 1;}
}
