// Windows owns the Direct3D window and the WASAPI device. The board worker
// finishes one guest field at a time, then hands over a snapshot. Windows
// messages and display pacing never become inputs to the emulated clock.
#include "core.hpp"
#include "controls_win32.hpp"
#include "windows_options.hpp"
#include "window_mode_win32.hpp"
#include "field_pipeline.hpp"
#include "startup.hpp"
#include "startup_cache.hpp"
#include "frame_waiter_win32.hpp"
#include "media.hpp"
#include "decoder_ffmpeg.hpp"
#include "rf_presentation.hpp"
#include "presenter_d3d11.hpp"
#include "sound_board.hpp"
#include "timing.hpp"
#include <algorithm>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <windows.h>
#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif
sr::BezelArtwork bezel_art;
bool running=true,debug_view=false;
void load_bezel(const std::filesystem::path &path) {
    HBITMAP bitmap = static_cast<HBITMAP>(
        LoadImageW(nullptr, path.c_str(), IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION));
    if (!bitmap)
        throw std::runtime_error("Cannot load cabinet bezel");
    HDC memory = CreateCompatibleDC(nullptr);
    BITMAP dimensions{};GetObject(bitmap,sizeof(dimensions),&dimensions);
    if(!sr::valid_bezel_size(unsigned(dimensions.bmWidth),unsigned(dimensions.bmHeight))) {
        if(memory)DeleteDC(memory);
        DeleteObject(bitmap);
        throw std::runtime_error("Cabinet bezel must be 4:3, at most 4096 per side, or legacy 640x520");
    }
    const unsigned height=unsigned(dimensions.bmHeight);
    const unsigned width=unsigned(dimensions.bmWidth);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), LONG(width), -LONG(height), 1, 32, BI_RGB};
    std::vector<std::uint32_t> source(std::size_t(width)*height);
    int rows = memory ? GetDIBits(memory, bitmap, 0, height, source.data(), &info, DIB_RGB_COLORS) : 0;
    if (memory)
        DeleteDC(memory);
    DeleteObject(bitmap);
    if (rows != int(height))
        throw std::runtime_error("Cannot read cabinet bezel pixels");
    bezel_art=sr::bezel_artwork(std::move(source),width,height);
}
LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    auto* mode=reinterpret_cast<sr::windows_host::WindowMode*>(GetWindowLongPtr(w,GWLP_USERDATA));
    if(mode && mode->handle_key(w,m,a,b))return 0;
    if(m==WM_DPICHANGED) {
        if(mode && mode->fullscreen) {mode->fit_monitor(w);return 0;}
        const auto* bounds=reinterpret_cast<const RECT*>(b);
        SetWindowPos(w,nullptr,bounds->left,bounds->top,bounds->right-bounds->left,
                     bounds->bottom-bounds->top,SWP_NOZORDER|SWP_NOACTIVATE);
        return 0;
    }
    if (m == WM_CLOSE) {
        running = false;
        return 0;
    }
    if (m == WM_ERASEBKGND)
        return 1;
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        BeginPaint(w, &ps);
        // Scheduled immutable snapshots belong to the graphics worker. Paint
        // messages must not submit an extra field or read mutable game buffers.
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProc(w, m, a, b);
}


int wmain(int argc, wchar_t **argv) {
    // Fractional coverage must target physical client pixels, without an
    // additional DWM bitmap enlargement on a monitor with scaled desktop UI.
    const auto set_awareness=reinterpret_cast<BOOL(WINAPI*)(DPI_AWARENESS_CONTEXT)>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetProcessDpiAwarenessContext"));
    if(set_awareness)set_awareness(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    else SetProcessDPIAware();
#if defined(_MSC_VER) && defined(_DEBUG)
    // Automated diagnostics must report assertions to stderr, not wait on a
    // modal desktop dialog that hides the failure from CTest.
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
#endif
    try {
        const auto narrow=[](const std::wstring& value) {
            const int size=WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
            std::string result(size,'\0');WideCharToMultiByte(CP_UTF8,0,value.data(),int(value.size()),result.data(),size,nullptr,nullptr);return result;
        };
        std::vector<std::string> arguments;for(int i=1;i<argc;++i)arguments.push_back(narrow(argv[i]));
        const auto settings=sr::windows_host::parse_options(arguments);
        const auto& runtime=settings.runtime;
        // Automated input and timing runs must not change the player's NVRAM.
        if (!runtime.no_save
            && (!runtime.rf_replay.empty() || !runtime.rf_record.empty() || !runtime.rf_metrics.empty()))
            throw std::invalid_argument("RF replay, recording and metrics require --no-save");
        if(!runtime.rf_record.empty() && (runtime.rf_warmup || !runtime.nvram_explicit ||
                                         std::filesystem::exists(runtime.nvram)))
            throw std::invalid_argument("RF recording requires cold NVRAM at a new --nvram path and no warmup");
        if((runtime.rf_warmup && (runtime.rf_replay.empty() || !runtime.real_time_startup)) ||
           (!runtime.rf_metrics.empty() && !runtime.frames))
            throw std::invalid_argument("RF warmup requires replay and real-time startup; metrics require bounded --frames");
        if(runtime.help) {
            std::cout << sr::windows_host::usage();
            sr::media::write_ffmpeg_notice(std::cout);
            return 0;
        }
        if(runtime.list_drivers) {std::cout<<"Video: Direct3D 11; audio: WASAPI shared quad (Windows speaker conversion); controls: Win32 keyboard/mouse + WinMM joystick\n";return 0;}
        if(runtime.list_devices) {sr::host::Win32Controls::list_devices();return 0;}
        if(runtime.test_inputs) {
            WNDCLASS wc{};wc.lpfnWndProc=proc;wc.hInstance=GetModuleHandle(nullptr);wc.lpszClassName=L"StarRiderInputCheck";
            RegisterClass(&wc);
            HWND window=CreateWindow(wc.lpszClassName,L"Star Rider input inspection",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                CW_USEDEFAULT,CW_USEDEFAULT,660,565,nullptr,nullptr,wc.hInstance,nullptr);
            if(!window)throw std::runtime_error("Cannot create input inspection window");
            struct Owner {HWND value;~Owner(){DestroyWindow(value);}} owner{window};
            sr::host::Win32Controls controls(window,runtime);std::string previous;
            for(unsigned field=0;running && (!runtime.frames || field<runtime.frames);++field) {
                MSG msg;while(PeekMessage(&msg,nullptr,0,0,PM_REMOVE)) {TranslateMessage(&msg);DispatchMessage(&msg);}
                auto input=controls.sample();if(controls.quit_requested())break;
                const auto report="steer="+std::to_string(input.steering_position)+" throttle="+std::to_string(input.throttle_position)+
                    " brake="+std::to_string(input.down ? 3 : std::max(0,input.brake_position))+" turbo="+std::to_string(input.turbo)+
                    " coin="+std::to_string(input.coin)+" start="+std::to_string(input.start1)+std::to_string(input.start2)+
                    " service="+std::to_string(input.test)+" advance="+std::to_string(input.advance);
                if(report!=previous) {std::cout<<report<<'\n';previous=report;}Sleep(16);
            }
            return 0;
        }
#if SR_DIAGNOSTICS
        // Exercise the production geometry with a known decoded coordinate image.
        if (settings.presentation_check) {
            WNDCLASS wc{};
            wc.lpfnWndProc = proc;
            wc.hInstance = GetModuleHandle(nullptr);
            wc.lpszClassName = L"StarRiderGpuCheck";
            RegisterClass(&wc);
            HWND window = CreateWindow(wc.lpszClassName, L"Star Rider GPU check", WS_OVERLAPPEDWINDOW, 0, 0,
                                       660, 565, nullptr, nullptr, wc.hInstance, nullptr);
            if (!window)
                throw std::runtime_error("Cannot create GPU check window");
            {
                Presenter gpu(window);
                gpu.verify_pixels();
                std::wcout << L"Direct3D pixel readback passed: " << gpu.device_name() << L'\n';
            }
            DestroyWindow(window);
            return 0;
        }
#endif
        const auto& assets=runtime.assets;
        sr::load(assets,runtime.nvram_explicit || runtime.no_save ? runtime.nvram : std::filesystem::path{});
        sr::use_disc_sync_timing();
        const auto file=runtime.rf_media.empty() ? assets/"video/StarRider_Indexed.mp4" : runtime.rf_media;
        Media media(file,Media::IndexedRf{},4);
        sr::load_indexed_rf(media);
        sr::SoundBoard sound(assets);
        sr::connect_sound(&sound);
        struct DisconnectSound { ~DisconnectSound(){sr::connect_sound(nullptr);} } disconnect_sound;
        auto rf_audio=!runtime.no_audio?sr::host::make_audio_output():nullptr;
        if(rf_audio && rf_audio->channels()!=media.audio_channels())
            throw std::runtime_error("RF audio output layout differs from mix");
        if(rf_audio)std::cout<<"Audio: native WASAPI quad (FL/FR/BL/BR), master 80%\n";
        const auto rf_replay=sr::read_rf_replay(runtime.rf_replay);
        for(unsigned field=0;field<runtime.rf_warmup;++field) {
            sr::tick(sr::rf_replay_input(rf_replay,field));sr::take_sound_audio();
        }
        sr::RfRecorder rf_recording(runtime.rf_record);
        std::ofstream rf_metrics;
        if(!runtime.rf_metrics.empty()) {
            rf_metrics.open(runtime.rf_metrics);
            if(!rf_metrics)throw std::runtime_error("Cannot open RF metrics");
            rf_metrics<<"field,picture\n";
        }
        WNDCLASS wc{};
        wc.lpfnWndProc = proc;
        wc.hInstance = GetModuleHandle(nullptr);
        wc.lpszClassName = L"StarRiderModern";
        wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
        RegisterClass(&wc);
        HWND window = CreateWindow(wc.lpszClassName, L"Star Rider 2026",
                                   WS_OVERLAPPEDWINDOW | WS_VISIBLE, CW_USEDEFAULT, CW_USEDEFAULT,
                                   660, 565, nullptr, nullptr, wc.hInstance, nullptr);
        if (!window)
            throw std::runtime_error("Cannot create game window");
        // Reverse destruction order joins graphics before destroying its
        // HWND, including when decoding, output or graphics throws.
        sr::windows_host::WindowMode window_mode;
        SetWindowLongPtr(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(&window_mode));
        struct WindowOwner { HWND value; ~WindowOwner(){DestroyWindow(value);} } window_owner{window};
        RECT client{0,0,runtime.width,runtime.height};AdjustWindowRect(&client,WS_OVERLAPPEDWINDOW,FALSE);
        SetWindowPos(window,nullptr,0,0,client.right-client.left,client.bottom-client.top,SWP_NOMOVE|SWP_NOZORDER|SWP_NOACTIVATE);
        if(runtime.fullscreen=="desktop" && !window_mode.set_fullscreen(window,true))
            throw std::runtime_error("Cannot enter borderless fullscreen");
        auto presenter=std::make_unique<Presenter>(window);
        load_bezel(sr::preferred_bezel_path(assets / L"frontal"));
        const auto display_bezel=bezel_art.pixels;
        debug_view=runtime.no_bezel;

        sr::FieldPacer pacer(true,std::chrono::milliseconds(100));
        FrameWaiter waiter;
        sr::RfPresentation rf_presentation(runtime.deinterlace);
        std::array<sr::RfScannedField,3> scanned_rf{};
        sr::Startup startup(runtime.real_time_startup);
        bool seed_rf_at_startup=!runtime.real_time_startup;
        std::uint64_t tick=0;
        unsigned runtime_fields=0;
        sr::host::Win32Controls controls(window,runtime);
        sr::host::Controls& input_host = controls;
        sr::host::VideoOutput& video_output = *presenter;
        sr::host::Waiter& clock_host = waiter;
        // Win32 events and device adapters remain on this thread. The
        // board worker alone owns CPUs, peripherals and live memory.
        // Sample the next field after releasing this field's picture
        // and PCM. Input polling cannot delay that ready output, and
        // its bezel choice stays associated with its own input.
        auto sample_input = [&](std::uint64_t field) -> std::optional<sr::Input> {
            MSG msg;
            while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&msg);
                DispatchMessage(&msg);
            }
            if (!running || (runtime.frames && runtime_fields >= runtime.frames)) return std::nullopt;
            video_output.check_error();
            auto in = input_host.sample();
            if (controls.quit_requested()) return std::nullopt;
            if (controls.take_bezel_toggle()) debug_view = !debug_view;
            if(!rf_replay.empty())in=sr::rf_replay_input(rf_replay,unsigned(field)+runtime.rf_warmup);
            return in;
        };
        sr::StartupCache cache(runtime.nvram,runtime.startup_cache && !runtime.real_time_startup && !runtime.no_save);
        std::optional<sr::PreparedField> cached_field;
        sr::FieldWorker worker([&](sr::Input input) {
            auto prepared=cached_field ? std::move(*cached_field) : sr::prepare_field(input);
            cached_field.reset();cache.observe(prepared);
            scanned_rf=sr::rf_recent_scans();
            return prepared;
        });
        auto pending_input=sample_input(tick);
        if(pending_input)cached_field=cache.restore();
        bool pending_debug=debug_view;
        std::vector<sr::EffectsSample> deferred_effects;
        if(pending_input)worker.submit(*pending_input);
        while (pending_input) {
            const auto in=*pending_input;
            const bool field_debug=pending_debug;
            ++runtime_fields;
            auto prepared = worker.finish();
            const auto request = prepared.request;
            ++tick;
            if(rf_recording)rf_recording.append(unsigned(tick-1),sr::rf_input_record(in));
            if(rf_metrics.is_open())rf_metrics<<unsigned(tick-1)+runtime.rf_warmup<<','
                <<request.frame<<'\n';
            auto rf_layers=[&](bool startup_preview=false) {
                sr::DisplayLayers layers{{},prepared.overlay,display_bezel,field_debug,bezel_art.width,bezel_art.height};
                if(seed_rf_at_startup && !startup_preview) {
                    rf_presentation.prime_startup(media,scanned_rf);
                    seed_rf_at_startup=false;
                }
                layers.foreground=runtime.foreground;
                rf_presentation.update(layers,media,scanned_rf.back(),request);
                return layers;
            };
            auto submit_next_input=[&] {
                pending_input=sample_input(tick);
                pending_debug=debug_view;
                if(pending_input)worker.submit(*pending_input);
            };

            // Sample startup video at up to 10 Hz without field pacing
            // or audio back-pressure. The normal output epoch begins
            // only at the success page; emulated board time is intact.
            if(startup.skip_output(prepared.startup_ready)) {
                const auto now=std::chrono::steady_clock::now();
                if(request.redraw && startup.sample_video(now)) {
                    video_output.present_layers_at(rf_layers(true),now,unsigned(tick-1)+runtime.rf_warmup);
                }
                submit_next_input();
                continue;
            }

            if (!request.redraw) {
                // Preserve audio until the next redraw.
                deferred_effects.insert(deferred_effects.end(),prepared.effects.begin(),prepared.effects.end());
                submit_next_input();
                continue;
            }
            if(!deferred_effects.empty()) {
                deferred_effects.insert(deferred_effects.end(),prepared.effects.begin(),prepared.effects.end());
                prepared.effects.swap(deferred_effects);
                deferred_effects.clear();
            }
            auto layers=rf_layers();
            const auto& effects=prepared.effects;
            auto mixed=media.audio(request.frame,request.step,effects,
                {request.transport_enabled,request.seek,unsigned(effects.size())});
            const auto deadline=pacer.schedule(std::chrono::steady_clock::now()).due;
            clock_host.until(deadline);
            video_output.present_layers_at(layers,deadline,unsigned(tick-1)+runtime.rf_warmup);
            if(rf_audio) {
                for(auto& sample:mixed)sample=short(int(sample)*80/100);
                rf_audio->submit(mixed);
            }
            submit_next_input();
        }
        worker.stop();
        if(rf_audio)rf_audio->drain();
        if(!runtime.no_save)sr::save(runtime.nvram);
        if(!presenter->drain())throw std::runtime_error("Presentation drain timed out");
        rf_recording.finish();
        if(rf_metrics.is_open()) {
            rf_metrics.close();
            if(!rf_metrics)throw std::runtime_error("Cannot finish Windows RF metrics");
        }
        presenter.reset();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
