#include "controls_win32.hpp"
#include "windows_options.hpp"
#include "window_mode_win32.hpp"
#include <fstream>
#include <iostream>
#include <stdexcept>
namespace {void require(bool value,const char* message){if(!value)throw std::runtime_error(message);}}
int main() {
    try {
        // Exercise real HWND style/placement transitions without showing a window.
        WNDCLASSW wc{};wc.lpfnWndProc=DefWindowProcW;wc.hInstance=GetModuleHandle(nullptr);
        wc.lpszClassName=L"StarRiderWindowModeCheck";RegisterClassW(&wc);
        HWND window=CreateWindowW(wc.lpszClassName,L"mode check",WS_OVERLAPPEDWINDOW,
            80,90,720,540,nullptr,nullptr,wc.hInstance,nullptr);
        require(window!=nullptr,"Create mode-check window");
        struct WindowOwner {HWND window;~WindowOwner(){DestroyWindow(window);}} owner{window};
        sr::windows_host::WindowMode mode;
        RECT before{};GetWindowRect(window,&before);
        const LPARAM alt=LPARAM(1)<<29,repeat=LPARAM(1)<<30;
        require(!mode.handle_key(window,WM_KEYDOWN,VK_RETURN,0),"Plain Enter must not toggle");
        require(mode.handle_key(window,WM_SYSKEYDOWN,VK_RETURN,alt) && mode.fullscreen,"Alt+Enter enters fullscreen");
        require((GetWindowLongPtr(window,GWL_STYLE)&WS_OVERLAPPEDWINDOW)==0,"Fullscreen has no resizing frame");
        MONITORINFO monitor{sizeof(monitor)};GetMonitorInfo(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
        require(mode.handle_key(window,WM_SYSCHAR,VK_RETURN,alt) && mode.fullscreen,"Translated shortcut consumed without toggle");
        RECT full{};GetWindowRect(window,&full);
        require(EqualRect(&full,&monitor.rcMonitor),"Borderless fills monitor");
        require(mode.handle_key(window,WM_SYSKEYDOWN,VK_RETURN,alt|repeat) && mode.fullscreen,"Alt+Enter repeat ignored");
        require(mode.handle_key(window,WM_SYSKEYDOWN,VK_RETURN,alt) && !mode.fullscreen,"Alt+Enter restores window");
        RECT restored{};GetWindowRect(window,&restored);
        require(EqualRect(&before,&restored),"Window bounds restored exactly");
        require((GetWindowLongPtr(window,GWL_STYLE)&WS_OVERLAPPEDWINDOW)==WS_OVERLAPPEDWINDOW,"Restored window is resizable");
        require(mode.set_fullscreen(window,true) && mode.set_fullscreen(window,false),"Repeated mode roundtrip");
        using sr::host::Win32Controls;
        auto runtime=sr::windows_host::parse_options({"--no-config","--test-inputs"}).runtime;
        require(runtime.steering_axis=="none" && runtime.drive_axis=="none","Windows keyboard defaults");
        runtime.joysticks.emplace_back("panel","none");
        runtime.bindings={{"left","button:panel:2&!key:Left Shift"},{"turbo","hat:panel:0:left"},
            {"up","button:panel:3"},{"test","button:panel:2&key:Left Shift"},
            {"quit","key:Left Shift&key:vk27"},{"start2","key:F13"}};
        runtime.steering_axis="panel:0";runtime.drive_axis="panel:1";
        Win32Controls controls(nullptr,runtime);Win32Controls::State snapshot;
        auto& panel=snapshot.joysticks["panel"];panel.attached=true;panel.axis_count=2;
        panel.axes[0]=32767;panel.axes[1]=-32768;
        auto input=controls.sample(snapshot);require(input.steering_position==63 && input.throttle_position==15,"Absolute WinMM calibration");
        for(const auto [raw,stage]:{std::pair{0,0},std::pair{12000,1},std::pair{22000,2},std::pair{29491,3}}) {
            panel.axes[1]=raw;input=controls.sample(snapshot);
            require(input.brake_position==stage && !input.down && input.throttle_position==0,"WinMM preserves independent analog brake stages");
        }
        panel.axes[1]=-29492;input=controls.sample(snapshot);
        require(input.throttle_position==15 && input.brake_position==0,"WinMM tolerant forward endpoint");
        panel.buttons[2]=true;input=controls.sample(snapshot);require(input.left && input.steering_position==-1,"Button drives digital steering ramp");
        snapshot.keys[VK_LSHIFT]=true;input=controls.sample(snapshot);require(!input.left && input.test,"Shifted chord with ordinary suppression");
        panel.hat=8;panel.buttons[3]=true;input=controls.sample(snapshot);
        require(input.turbo && input.up && input.throttle_position==-1,"Hat drives turbo; button drives throttle ramp");
        snapshot.keys[VK_F13]=true;input=controls.sample(snapshot);require(input.start2,"Arbitrary function-key mapping");
        snapshot.keys[VK_F1]=true;controls.sample(snapshot);require(controls.take_bezel_toggle() && !controls.take_bezel_toggle(),"Bezel toggle edge");
        controls.sample(snapshot);require(!controls.take_bezel_toggle(),"Held bezel does not repeat");
        snapshot.focused=false;input=controls.sample(snapshot);
        require(!input.up && !input.left && !input.turbo && !input.test && input.steering_position==32 && input.throttle_position==0 && input.brake_position==0,"Focus loss neutralizes all controls");
        snapshot.focused=true;panel.attached=false;snapshot.keys.fill(false);input=controls.sample(snapshot);
        require(input.steering_position==32 && input.throttle_position==0 && !input.down && input.brake_position==0,"Disconnect neutralizes axes");
        snapshot.keys[VK_LSHIFT]=true;snapshot.keys[VK_ESCAPE]=true;controls.sample(snapshot);require(controls.quit_requested(),"Remapped shifted exit");
        std::cout<<"Windows mapped keyboard/button/hat/chord, axes, focus/disconnect and exit checks passed\n";
    }catch(const std::exception& error){std::cerr<<error.what()<<'\n';return 1;}
}
