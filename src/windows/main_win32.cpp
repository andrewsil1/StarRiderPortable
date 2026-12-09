// Windows owns the Direct3D window and the WASAPI device. The board worker
// finishes one guest field at a time, then hands over a snapshot. Windows
// messages and display pacing never become inputs to the emulated clock.
#include "core.hpp"
#include "controls_win32.hpp"
#include "windows_options.hpp"
#include "window_mode_win32.hpp"
#include "frontend.hpp"
#include "field_pipeline.hpp"
#include "startup.hpp"
#include "startup_cache.hpp"
#include "frame_waiter_win32.hpp"
#include "media.hpp"
#include "rf_presentation.hpp"
#include "presenter_d3d11.hpp"
#if SR_DIAGNOSTICS
#include "diagnostics/quiet_playback.hpp"
#endif
#include "sound_board.hpp"
#include "timing.hpp"
#include "video_background.hpp"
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
std::vector<std::uint32_t> pixels(640 * 480), background(640 * 480);
std::vector<std::uint32_t> bezel_pixels, presented(640 * 480);
sr::BezelArtwork bezel_art;
bool running = true, debug_view = false;
void compose_window_frame() {
    sr::FieldRenderer::cabinet(pixels, bezel_pixels, debug_view, presented);
}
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
    bezel_pixels=sr::diagnostic_bezel(bezel_art);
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


#if SR_DIAGNOSTICS
#include "diagnostics/frontend_helpers.hpp"

#endif
void video_background(const std::vector<std::uint32_t> &v, const sr::VideoRequest &r) {
    sr::video_background(v,r,background);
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
        const auto widen=[](const std::string& value) {
            const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
            if(!size && !value.empty())throw std::invalid_argument("Invalid UTF-8 argument/config value");
            std::wstring result(size,L'\0');MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),size);return result;
        };
        std::vector<std::string> arguments;for(int i=1;i<argc;++i)arguments.push_back(narrow(argv[i]));
        const auto settings=sr::windows_host::parse_options(arguments);
        const auto& runtime=settings.runtime;
        const bool rf=!runtime.rf_media.empty();
        if(!rf && (!runtime.rf_replay.empty() || !runtime.rf_metrics.empty() || !runtime.rf_record.empty() || runtime.rf_warmup))
            throw std::invalid_argument("RF replay, warmup and metrics require --rf-media");
        if (rf && settings.legacy.size() != 1)
            throw std::invalid_argument("RF media requires normal playback");
        // Automated input and timing runs must not change the player's NVRAM.
        if (rf && !runtime.no_save
            && (!runtime.rf_replay.empty() || !runtime.rf_record.empty() || !runtime.rf_metrics.empty()))
            throw std::invalid_argument("RF replay, recording and metrics require --no-save");
        if(!runtime.rf_record.empty() && (runtime.rf_warmup || !runtime.nvram_explicit ||
                                         std::filesystem::exists(runtime.nvram)))
            throw std::invalid_argument("RF recording requires cold NVRAM at a new --nvram path and no warmup");
        if((runtime.rf_warmup && (runtime.rf_replay.empty() || !runtime.real_time_startup)) ||
           (!runtime.rf_metrics.empty() && !runtime.frames))
            throw std::invalid_argument("RF warmup requires replay and real-time startup; metrics require bounded --frames");
        if(runtime.help) {std::cout<<sr::windows_host::usage();return 0;}
        if(runtime.list_drivers) {std::cout<<"Video: Direct3D 11; audio: WASAPI shared quad (Windows speaker conversion); controls: Win32 keyboard/mouse + WinMM joystick\n";return 0;}
        if(runtime.list_devices) {sr::host::Win32Controls::list_devices();return 0;}
        // Keep the established diagnostic dispatch unchanged after resolving the
        // config/CLI layers. Wide storage owns every pointer for this call.
        std::vector<std::wstring> normalized{argv[0]};for(const auto& arg:settings.legacy)normalized.push_back(widen(arg));
        std::vector<wchar_t*> normalized_argv;for(auto& arg:normalized)normalized_argv.push_back(arg.data());
        normalized_argv.push_back(nullptr);
        argc=int(normalized.size());argv=normalized_argv.data();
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
        if (argc < 2) {
#if SR_DIAGNOSTICS
            std::cout << "Usage: starrider ASSET_DIRECTORY [--headless TICKS | --scripted-check TICKS | "
                         "--media-check | --trace OUTPUT.csv | --preview OUTPUT.ppm | --playback-check "
                         "OUTPUT.csv | --playback-quiet OUTPUT.json | --no-inhibition | --disc-data FILE]\n";
#else
            std::cout << "Usage: starrider ASSET_DIRECTORY\n";
#endif
            return 2;
        }

#if SR_DIAGNOSTICS
        // Exercise the production geometry with a known decoded coordinate image.
        if (argc == 2 && std::wstring(argv[1]) == L"--presentation-check") {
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
        // This diagnostic needs neither ROMs nor a decoder or audio device.
        if (argc == 4 && std::wstring(argv[2]) == L"--geometry-check") {
            std::vector<std::uint32_t> pattern(760 * 488);
            for (int y = 0; y < 488; ++y)
                for (int x = 0; x < 760; ++x) {
                    int bottom = 487 - y;
                    pattern[y * 760 + x] =
                        0xff000000u | (((x ^ bottom) & 255) << 16) | ((bottom & 255) << 8) | (x & 255);
                }
            int positions[] = {-50, -699, -433, -169};
            for (int mode = 0; mode < 4; ++mode) {
                video_background(pattern, {0, 0, positions[mode], mode != 0, true});
                save_ppm(std::filesystem::path(argv[3]) /
                             ("modern-geometry-" + std::to_string(mode) + ".ppm"),
                         background, 640, 480);
            }
            return 0;
        }

#endif
        std::filesystem::path assets = argv[1];
#if !SR_DIAGNOSTICS
        if (argc != 2) throw std::runtime_error("Release accepts only ASSET_DIRECTORY");
#endif
        sr::load(assets, (rf && runtime.no_save) || runtime.nvram_explicit ? runtime.nvram : std::filesystem::path{});

#if SR_DIAGNOSTICS
        const bool captured_data = argc > 2 && std::wstring(argv[2]) == L"--disc-data";
        if (captured_data) {
            if (argc != 4) throw std::runtime_error("--disc-data requires a decoded packet file");
            sr::diagnostic_disc_data(argv[3]);
        }
        sr::use_disc_sync_timing();
        bool scripted = argc > 2 && std::wstring(argv[2]) == L"--scripted-check";
        constexpr bool legacy_trace=false;
        bool trace = legacy_trace || (argc > 2 && std::wstring(argv[2]) == L"--trace");

        if (trace && argc != 4)
            throw std::runtime_error("--trace requires an output CSV path");
        bool preview = argc > 2 && std::wstring(argv[2]) == L"--preview";
        bool text_check = argc > 2 && std::wstring(argv[2]) == L"--text-check";
        if (text_check && argc != 4)
            throw std::runtime_error("--text-check requires an output directory");
        constexpr bool legacy_playback=false;
        const bool quiet_playback=argc>2 && std::wstring(argv[2])==L"--playback-quiet";
        bool playback = quiet_playback || legacy_playback || (argc > 2 && std::wstring(argv[2]) == L"--playback-check");
        bool scenes = argc > 2 && std::wstring(argv[2]) == L"--scene-check";
        if (scenes && argc != 4)
            throw std::runtime_error("--scene-check requires an output directory");
        const bool warm_playback=playback && !legacy_playback && argc==6 && std::wstring(argv[4])==L"--start-field";
        const bool recorded_playback=playback && !legacy_playback && argc==6 && std::wstring(argv[4])==L"--recorded-inputs";
        const unsigned playback_first=recorded_playback?13000:warm_playback?std::stoul(argv[5]):quiet_playback?7000:0;
        if(!recorded_playback && playback_first>7000) throw std::runtime_error("Playback warmup must not exceed 7000 fields");
        if (playback && argc != 4 && !warm_playback && !recorded_playback)
            throw std::runtime_error("Playback check requires OUTPUT [--start-field 0..7000 | --recorded-inputs FILE]");
        std::vector<unsigned char> recorded_inputs;
        if(recorded_playback) {
            std::ifstream recording(std::filesystem::path(argv[5]),std::ios::binary);
            recorded_inputs={std::istreambuf_iterator<char>(recording),{}};
            if(recorded_inputs.size()!=36000)throw std::runtime_error("Expected 18000 recorded input fields");
        }
        const auto recorded_input=[&](unsigned field) {
            const unsigned m=recorded_inputs.at(field*2)|(unsigned(recorded_inputs.at(field*2+1))<<8);
            return sr::Input{bool(m&1),bool(m&2),bool(m&4),bool(m&8),bool(m&16),
                bool(m&64),bool(m&128),bool(m&256),bool(m&512),bool(m&1024),bool(m&2048)};
        };
        sr::VideoRequest final_request{};
        if (scripted || preview || trace || text_check ||
            (argc > 2 && std::wstring(argv[2]) == L"--headless")) {
            sr::SoundBoard replay_sound(assets);
            sr::connect_sound(&replay_sound);
            struct ReplaySoundOwner {~ReplaySoundOwner(){sr::connect_sound(nullptr);}} replay_owner;
            sr::load_disc_data(assets / L"video/StarRider_H264.mp4");
            int count = (preview || trace || text_check) ? 15000 : (argc > 3 ? std::stoi(argv[3]) : 15000);
            int next_text_tick = 6000;
            if (text_check)
                sr::trace_blits(std::filesystem::path(argv[3]) / "blits.csv");
            std::ofstream trace_log;
            std::ofstream command_log;
            int trace_tick = 0;
            if (trace) {
                trace_log.open(std::filesystem::path(argv[3]));
                if (!trace_log)
                    throw std::runtime_error("Cannot open trace output");
                trace_log << "tick,pc,frame,step,displacement,expanded,gate,next_frame,framebuffer_hash,"
                             "a,b,x,y,u,s,dp,flags,ram_hash,vram_hash,nvram_hash\n";
                command_log.open(std::filesystem::path(std::wstring(argv[3]) + L".commands.csv"));
                if (!command_log)
                    throw std::runtime_error("Cannot open command trace output");
                command_log << "tick,pc,value\n";
                sr::observe_disc_commands([&](int pc, int value) {
                    command_log << trace_tick << ',' << pc << ',' << value << '\n';
                });
            }
            bool reached_level = false;
            for (int i = 0; i < count; ++i) {
                trace_tick = i;
                sr::Input in;
                if (scripted || preview || trace || text_check)
                    in = disc_sync_input(i);
                auto r = sr::tick(in);
                if (r.redraw) {
                    final_request = r;
                    if (text_check && i >= next_text_tick) {
                        sr::composite(pixels, background);
                        save_ppm(std::filesystem::path(argv[3]) / ("text-" + std::to_string(i) + ".ppm"),
                                 pixels, 640, 480);
                        next_text_tick += 200;
                    }
                    if (trace) {
                        // Hash the game overlay against black, independently of video decoding.
                        // Compare runs using the same externally supplied assets and inputs.
                        sr::composite(pixels, background);
                        std::uint64_t hash = 14695981039346656037ull;
                        for (auto pixel : pixels)
                            for (unsigned shift = 0; shift < 24; shift += 8) {
                                hash ^= (pixel >> shift) & 255;
                                hash *= 1099511628211ull;
                            }
                        auto state = sr::diagnostic_state();
                        trace_log << i << ',' << sr::program_counter() << ',' << r.frame << ',' << r.step
                                  << ',' << r.displacement << ',' << r.expanded << ','
                                  << sr::read_memory(0xa136) << ',' << sr::frame_number() << ',' << hash
                                  << ',' << state.a << ',' << state.b << ',' << state.x << ',' << state.y
                                  << ',' << state.u << ',' << state.s << ',' << state.dp << ',' << state.flags
                                  << ',' << state.ram_hash << ',' << state.vram_hash << ','
                                  << state.nvram_hash << '\n';
                    }
                }
                reached_level |= r.frame > 3939;
                if (i % 300 == 0)
                    std::cout << i << "," << r.frame << "," << r.step << ",PC=" << std::hex
                              << sr::program_counter() << std::dec << "\n";
            }
            if ((scripted || trace) && !reached_level)
                throw std::runtime_error("Scripted input failed to reach Cubitania");
            if (trace) {
                sr::observe_disc_commands({});
                trace_log.flush();
                command_log.flush();
                if (!trace_log || !command_log)
                    throw std::runtime_error("Failed writing trace output");
            }
            if (!preview)
                return 0;
        }

#endif
        {
            std::unique_ptr<Media> media_owner;
            if(rf)media_owner=std::make_unique<Media>(runtime.rf_media,Media::IndexedRf{},4);
            else media_owner=std::make_unique<Media>(assets / L"video/StarRider_H264.mp4",
                !runtime.no_audio
                SR_DIAGNOSTIC(&& !preview && !scenes && !(argc > 2 && std::wstring(argv[2]) == L"--media-check")));
            auto& media=*media_owner;
#if SR_DIAGNOSTICS
            if (scenes) {
                for (int ordinal :
                     {0,     2,     3,     4,     67,    68,    69,    3838,  3839,  3840,  3938,
                      3939,  3940,  8098,  8099,  8100,  12558, 12559, 12560, 15918, 15919, 15920,
                      19628, 19629, 19630, 23338, 23339, 23340, 27498, 27499, 27500, 31960}) {
                    auto image = media.frame(ordinal);
                    save_ppm(std::filesystem::path(argv[3]) / ("frame-" + std::to_string(ordinal) + ".ppm"),
                             image, 760, 488);
                }
            } else if (preview) {
                video_background(media.frame(final_request.frame), final_request);
                sr::composite(pixels, background);
                std::ofstream snap(argc > 3 ? std::filesystem::path(argv[3])
                                            : std::filesystem::path(L"preview.ppm"),
                                   std::ios::binary);
                snap << "P6\n640 480\n255\n";
                for (auto c : pixels) {
                    snap.put(char(c >> 16));
                    snap.put(char(c >> 8));
                    snap.put(char(c));
                }
            } else if (argc > 2 && std::wstring(argv[2]) == L"--media-check") {
                std::ofstream log(assets / L"video/modern_seek_checks.csv");
                std::uint64_t first68 = 0;
                for (int f : {0, 68, 3839, 3939, 8099, 12559, 15919, 19629, 23339, 27499, 31960, 3, 68, 67,
                              100, 104}) {
                    auto image = media.frame(f);
                    std::uint64_t hash = 1469598103934665603ull;
                    for (auto c : image) {
                        hash ^= c & 0xffffff;
                        hash *= 1099511628211ull;
                    }
                    if (f == 68) {
                        if (first68 && hash != first68)
                            throw std::runtime_error("Repeat seek changed pixels");
                        first68 = hash;
                    }
                    log << f << "," << hash << "\n";
                    std::cout << f << " OK\n";
                }
                bool audible = false;
                for (int f : {68, 3939, 3940, 8099, 12559, 3}) {
                    auto samples = media.audio(f, 1, false);
                    if (samples.size() < 3202 || samples.size() > 3204)
                        throw std::runtime_error("Rational audio length");
                    audible |= std::any_of(samples.begin(), samples.end(), [](short v) { return v != 0; });
                    std::cout << "Audio frame " << f << " decoded " << samples.size() / 2 << " samples\n";
                }
                if (!audible)
                    throw std::runtime_error("Decoded audio is unexpectedly silent");
                for (int step : {0, -1, -2}) {
                    auto samples = media.audio(3939, step, false);
                    if (std::any_of(samples.begin(), samples.end(), [](short v) { return v != 0; }))
                        throw std::runtime_error("Held/reverse audio not muted");
                }
                // Known front/rear buses add exactly 1024 PCM units per channel.
                // Exercise seeks and speed changes through the real FFmpeg decoder;
                // held/reverse disc muting must not mute independently generated effects.
                Media dry(assets / L"video/StarRider_H264.mp4", false);
                Media wet(assets / L"video/StarRider_H264.mp4", false);
                int effect_frames[] = {3939, 67, 3839, 3939, 12559, 3};
                int effect_steps[] = {0, -1, 1, 4, 2, 0};
                for (int n = 0; n < 6; ++n) {
                    auto plain = dry.audio(effect_frames[n], effect_steps[n], false);
                    std::vector<sr::EffectsSample> effects(plain.size() / 2, {.125f,.125f,-.0625f,-.0625f});
                    auto mixed = wet.audio(effect_frames[n], effect_steps[n], false, effects);
                    for (size_t sample = 0; sample < plain.size(); ++sample)
                        if (mixed[sample] != std::clamp(int(plain[sample]) + 1024, -32768, 32767))
                            throw std::runtime_error(
                                "Transport operation changed the independent effects mix");
                }
            } else
#endif
            {
                sr::SoundBoard sound(assets);

#if SR_DIAGNOSTICS
                constexpr bool compatibility_timing=false;
                const bool no_inhibition=argc>2 && std::wstring(argv[2])==L"--no-inhibition";
                sr::use_disc_sync_timing(!no_inhibition);

#endif
#if !SR_DIAGNOSTICS
                sr::use_disc_sync_timing();
#endif
                if(rf)sr::load_indexed_rf(media);
                else {
                // Only the legacy player loads a separate Manchester sidecar.
                // Indexed playback reads that data directly from the MP4.
#if SR_DIAGNOSTICS
                if(!legacy_playback && !compatibility_timing && !captured_data)
#endif
                    sr::load_disc_data(assets / L"video/StarRider_H264.mp4");
                }
                sr::connect_sound(&sound);
                struct DisconnectSound { ~DisconnectSound(){sr::connect_sound(nullptr);} } disconnect_sound;

#if SR_DIAGNOSTICS
                // Simulate startup with the production core before a bounded
                // live replay. Discard warmup audio; never write test NVRAM.
                for(unsigned field=0;field<playback_first;++field) {
                    sr::tick(recorded_playback?recorded_input(field):sr::Input{});sr::take_sound_audio();
                }

#endif
                auto rf_audio=rf && !runtime.no_audio?sr::host::make_audio_output():nullptr;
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
                const auto disc_sampling=sr::disc_sampling_mode(runtime.video_filter);
                const bool full_gpu=disc_sampling==sr::DiscSampling::full;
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
                SR_DIAGNOSTIC(if(quiet_playback)SetWindowPos(window,nullptr,100,100,660,565,SWP_NOZORDER|SWP_NOACTIVATE);)
                auto presenter = std::make_unique<Presenter>(window,runtime.video_filter);
                SetWindowTextW(window, L"Star Rider 2026");
#if SR_EXPERIMENTAL_GPU_VIDEO
                SetWindowTextW(window,full_gpu ? L"Star Rider experiment - FULL GPU cubic" : L"Star Rider experiment - LEFT existing / RIGHT GPU cubic");
#endif
                if(rf)SetWindowTextW(window,L"Star Rider - Direct3D 11 (RF video)");
                load_bezel(sr::preferred_bezel_path(assets / L"frontal"));
                const auto display_bezel=bezel_art.pixels;
                debug_view=runtime.no_bezel;

#if SR_DIAGNOSTICS
                std::unique_ptr<sr::diagnostics::QuietPlayback> quiet;
                if(quiet_playback) quiet=std::make_unique<sr::diagnostics::QuietPlayback>(3000);
                unsigned deadline_rebases=0;

#endif
                auto deadline = std::chrono::steady_clock::now();
                sr::FieldPacer pacer(
#if SR_DIAGNOSTICS
                    !legacy_playback
#else
                    true
#endif
                    ,std::chrono::milliseconds(100));
                FrameWaiter waiter;

#if SR_DIAGNOSTICS
                auto origin = deadline;
                auto elapsed_ms = [](auto begin, auto end) {
                    return std::chrono::duration<double, std::milli>(end - begin).count();
                };
                std::ofstream profile;
                int tick = int(playback_first), captures = 0;
                bool captured_left = false, captured_right = false;
                double accumulated_core_ms = 0;
                auto previous_paint = origin;
                if (playback && !quiet_playback) {
                    profile.open(std::filesystem::path(argv[3]));
                    if (!profile)
                        throw std::runtime_error("Cannot open playback log");
                    profile
                        << "tick,frame,step,displacement,expanded,left,right,start_ms,core_ms,video_ms,"
                           "composite_ms,paint_ms,audio_ms,work_ms,lateness_ms,position_valid,"
                           "queued_samples,active_buffers,resets,busy_slot_resets,paint_interval_ms,"
                           "main_cycles,main_instructions,sound_cycles,rendered_samples,ready_lateness_ms,"
                           "dxgi_valid,dxgi_present_count,dxgi_refresh_count,dxgi_sync_qpc,transport_enabled,seek,presentation_rate_hz,decode_ms,transform_ms\n";
                    std::wofstream device(std::filesystem::path(std::wstring(argv[3]) + L".device.txt"));
                    device << media.output_device() << L'\n';
                }

#endif
#if !SR_DIAGNOSTICS
                int tick = 0;
#endif
                sr::FieldRenderer renderer;
                std::optional<sr::RfPresentation> rf_presentation;
                if(rf)rf_presentation.emplace();
                std::array<sr::RfScannedField,3> scanned_rf{};
                renderer.retain_disc_source(disc_sampling!=sr::DiscSampling::current);
                sr::Startup startup(runtime.real_time_startup
                    SR_DIAGNOSTIC(|| playback)
                );
                bool seed_rf_at_startup=rf && !runtime.real_time_startup SR_DIAGNOSTIC(&& !playback);
                sr::host::Win32Controls controls(window,runtime);
                unsigned runtime_fields=0;
                sr::host::Controls& input_host = controls;
                sr::host::VideoSource& video_host = media;
                sr::host::FieldAudio& audio_host = media;
                sr::host::VideoOutput& video_output = *presenter;
                sr::host::Waiter& clock_host = waiter;
                // Win32 events and device adapters remain on this thread. The
                // board worker alone owns CPUs, peripherals and live memory.
                // Sample the next field after releasing this field's picture
                // and PCM. Input polling cannot delay that ready output, and
                // its bezel choice stays associated with its own input.
                auto sample_input = [&](int field) -> std::optional<sr::Input> {
#if SR_DIAGNOSTICS
                    if (playback && field >= int(playback_first)+(legacy_playback ? 15000 : warm_playback || quiet_playback || recorded_playback ? 3000 : 2400))
                        return std::nullopt;
#endif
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
#if SR_DIAGNOSTICS
                    if (playback) {
                        in = scripted_input(field);
                        in.left = field >= 12500 && field < 13000;
                        in.right = field >= 13500 && field < 14000;
                        if (!legacy_playback)
                            in = compatibility_timing ? field_input(field) : disc_sync_input(field);
                        if (recorded_playback) in = recorded_input(unsigned(field));
                    }
#else
                    (void)field;
#endif
                    if(!rf_replay.empty())in=sr::rf_replay_input(rf_replay,unsigned(field)+runtime.rf_warmup);
                    return in;
                };
                sr::StartupCache cache(runtime.nvram,runtime.startup_cache && !runtime.real_time_startup && !runtime.no_save
                    SR_DIAGNOSTIC(&& !playback && !legacy_playback && !compatibility_timing && !no_inhibition && !captured_data));
                std::optional<sr::PreparedField> cached_field;
                sr::FieldWorker worker([&](sr::Input input) {
                    auto prepared=cached_field ? std::move(*cached_field) : sr::prepare_field(input);
                    cached_field.reset();cache.observe(prepared);
                    if(rf) {
                        scanned_rf=sr::rf_recent_scans();
                    }
                    SR_DIAGNOSTIC(prepared.sound_cycles=sound.cycles();)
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
                    SR_DIAGNOSTIC(auto begin = std::chrono::steady_clock::now();)
                    auto prepared = worker.finish();
                    const auto request = prepared.request;
                    ++tick;
                    if(rf_recording)rf_recording.append(unsigned(tick-1),sr::rf_input_record(in));
                    if(rf_metrics.is_open())rf_metrics<<unsigned(tick-1)+runtime.rf_warmup<<','
                        <<request.frame<<'\n';
                    auto rf_layers=[&](bool startup_preview=false) {
                        sr::DisplayLayers layers{{},prepared.overlay,display_bezel,field_debug,bezel_art.width,bezel_art.height};
                        if(seed_rf_at_startup && !startup_preview) {
                            rf_presentation->prime_startup(media,scanned_rf);
                            seed_rf_at_startup=false;
                        }
                        rf_presentation->update(layers,media,scanned_rf.back(),request,unsigned(tick-1)+runtime.rf_warmup);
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
                            if(rf)video_output.present_layers_at(rf_layers(true),now,unsigned(tick-1)+runtime.rf_warmup);
                            else {
                            if(renderer.needs_background(request))renderer.background(video_host.frame(request.frame),request);
                            video_output.present_layers_at({renderer.background_pixels(),prepared.overlay,display_bezel,field_debug,bezel_art.width,bezel_art.height,renderer.disc_source(),request.displacement,request.expanded,full_gpu},
                                                           now,std::uint64_t(tick-1));
                            }
                        }
                        submit_next_input();
                        continue;
                    }

#if SR_DIAGNOSTICS
                    auto core_done = std::chrono::steady_clock::now();
                    accumulated_core_ms += prepared.core_ms;
                    auto video_done = core_done, composite_done = core_done, paint_done = core_done;
                    auto paint_begin = core_done;
                    double decode_ms=0,transform_ms=0;

#endif
                    if (!request.redraw) {
                        // The legacy diagnostic can tick without returning a
                        // picture. Preserve its audio until the next redraw,
                        // just as the former foreground take_sound_audio did.
                        deferred_effects.insert(deferred_effects.end(),prepared.effects.begin(),prepared.effects.end());
                        submit_next_input();
                        continue;
                    }
                    if(!deferred_effects.empty()) {
                        deferred_effects.insert(deferred_effects.end(),prepared.effects.begin(),prepared.effects.end());
                        prepared.effects.swap(deferred_effects);
                        deferred_effects.clear();
                    }
                    std::vector<short> mixed;
                    if (request.redraw) {
                        // Held disc frames need a new background only when the
                        // expander/pan geometry changes. Game overlays still draw
                        // every refresh, and the bezel remains in the final copy.
                        std::optional<sr::DisplayLayers> indexed_layers;
                        if(rf)indexed_layers=rf_layers();
                        else if (renderer.needs_background(request)) {
                            const auto &decoded=video_host.frame(request.frame);
                            SR_DIAGNOSTIC(const auto decode_done=std::chrono::steady_clock::now();)
                            renderer.background(decoded, request);

#if SR_DIAGNOSTICS
                            const auto transform_done=std::chrono::steady_clock::now();
                            decode_ms=elapsed_ms(core_done,decode_done);
                            transform_ms=elapsed_ms(decode_done,transform_done);

#endif
                        }
                        SR_DIAGNOSTIC(video_done = std::chrono::steady_clock::now();)
                        if(!rf && request.step) video_host.prefetch_frame(request.frame+request.step);
                        SR_DIAGNOSTIC(if(recorded_playback) {
                            renderer.composite(pixels,prepared.overlay);
                            sr::FieldRenderer::cabinet(pixels,bezel_pixels,field_debug,presented);
                        })
                        SR_DIAGNOSTIC(if(recorded_playback && !quiet_playback && ((request.frame>=9820 && request.frame<=9828) ||
                            (request.frame>=10820 && request.frame<=10828)))
                            save_ppm(std::filesystem::path(argv[3]).parent_path()/
                                ("large-live-"+std::to_string(tick-1)+"-"+std::to_string(request.frame)+".ppm"),pixels,640,480);)
                        // Prepare both picture and PCM before assigning their host
                        // release time. Device submission remains on this thread.
                        const auto& effects=prepared.effects;
                        mixed = audio_host.audio(request.frame, request.step, false, effects,
                                    {
#if SR_DIAGNOSTICS
                                     !legacy_playback, request.transport_enabled, request.seek,
                                     !legacy_playback ? unsigned(effects.size()) : 0
#else
                                     true, request.transport_enabled, request.seek, unsigned(effects.size())
#endif
                                    });
                        const auto ready_time = std::chrono::steady_clock::now();
                        SR_DIAGNOSTIC(composite_done = ready_time;)
                        // This backend's boundary is producer readiness, before
                        // enqueue. Actual DXGI returns remain separately observed.
                        const auto completion=pacer.schedule(ready_time);
                        deadline=completion.due;
                        SR_DIAGNOSTIC(if(completion.rebased)++deadline_rebases;)
                        // Keep the original field cadence. DXGI availability and
                        // Present run independently, after this timestamped copy.
                        clock_host.until(deadline);
                        SR_DIAGNOSTIC(paint_begin = std::chrono::steady_clock::now();)
                        if(indexed_layers)video_output.present_layers_at(*indexed_layers,deadline,unsigned(tick-1)+runtime.rf_warmup);
                        else video_output.present_layers_at({renderer.background_pixels(),prepared.overlay,display_bezel,field_debug,bezel_art.width,bezel_art.height,renderer.disc_source(),request.displacement,request.expanded,full_gpu},
                                                       deadline,std::uint64_t(tick-1));
                        SR_DIAGNOSTIC(paint_done = std::chrono::steady_clock::now();)
                    }
                    // Release prepared PCM only at the scheduled output boundary.
                    // Back-pressure still waits for device buffer ownership.
                    if(rf_audio) {
                        // Attenuate the final mix, not the individual cabinet lanes.
                        for(auto& sample:mixed)sample=short(int(sample)*80/100);
                        rf_audio->submit(mixed);
                    }
                    else if(!rf)audio_host.submit(mixed);

#if SR_DIAGNOSTICS
                    auto audio_done = std::chrono::steady_clock::now();
                    auto now = std::chrono::steady_clock::now();
#endif
                    // Release timing above belongs to this field; neither its
                    // audio measurement nor its deadline includes next input.
                    submit_next_input();

#if SR_DIAGNOSTICS
                    if(quiet)quiet->record(unsigned(tick-1),request,mixed,origin,begin,core_done,video_done,
                        composite_done,paint_begin,paint_done,audio_done,deadline,prepared.sound_cycles,media,
                        prepared.timing,prepared.master.ticks,presented,prepared.core_ms);
                    if (playback && !quiet_playback) {
                        auto output = media.output_stats();
                        const auto& timing = prepared.timing;
                        auto display = presenter->stats();
                        profile << tick - 1 << ',' << request.frame << ',' << request.step << ','
                                << request.displacement << ',' << request.expanded << ',' << in.left << ','
                                << in.right << ',' << elapsed_ms(origin, begin) << ',' << accumulated_core_ms
                                << ',' << elapsed_ms(core_done, video_done) << ','
                                << elapsed_ms(video_done, composite_done) << ','
                                << elapsed_ms(paint_begin, paint_done) << ','
                                << elapsed_ms(paint_done, audio_done) << ','
                                << accumulated_core_ms + elapsed_ms(core_done, composite_done) +
                                       elapsed_ms(paint_begin, audio_done)
                                << ',' << elapsed_ms(deadline, now) << ',' << output.position_valid << ','
                                << output.queued_samples << ',' << output.active_buffers << ','
                                << output.resets << ',' << output.busy_slot_resets << ','
                                << elapsed_ms(previous_paint, paint_done) << ',' << timing.cycles << ','
                                << timing.instructions << ',' << prepared.sound_cycles << ','
                                << output.rendered_samples << ',' << elapsed_ms(deadline, composite_done)
                                << ',' << display.valid << ',' << display.present_count << ','
                                << display.refresh_count << ',' << display.sync_qpc << ','
                                << request.transport_enabled << ',' << request.seek << ','
                                << (legacy_playback ? 30000.0 / 1001 : 60000.0 / 1001) << ',' << decode_ms << ',' << transform_ms << '\n';
                        previous_paint = paint_done;
                        accumulated_core_ms = 0;
                        int phase = request.frame >= 4200   ? 4
                                    : request.frame >= 3939 ? 3
                                    : request.frame >= 3839 ? 2
                                    : request.frame >= 68   ? 1
                                                            : 0;
                        if (phase > captures) {
                            captures = phase;
                            save_ppm(std::filesystem::path(argv[3]).parent_path() /
                                         ("live-" + std::to_string(phase) + "-" +
                                          std::to_string(request.frame) + ".ppm"),
                                     pixels, 640, 480);
                        }
                        if ((in.left && tick >= (legacy_playback ? 12800 : 1740) && !captured_left) ||
                            (in.right && tick >= (legacy_playback ? 13800 : 1940) && !captured_right)) {
                            save_ppm(std::filesystem::path(argv[3]).parent_path() /
                                         (in.left ? "turn-left.ppm" : "turn-right.ppm"),
                                     pixels, 640, 480);
                            if (in.left)
                                captured_left = true;
                            else
                                captured_right = true;
                        }
                        if (tick >= int(playback_first)+(legacy_playback ? 15000 : warm_playback || recorded_playback ? 3000 : 2400))
                            running = false;
                    }
                }
                // Join even on cancellation before diagnostics, NVRAM or sound
                // teardown can inspect/release the single-instance board.
                worker.stop();
                const auto workload_done=std::chrono::steady_clock::now();
                const auto workload_output=media.output_stats();
                if(rf_audio)rf_audio->drain();
                media.drain();
                if(playback && !presenter->drain())throw std::runtime_error("Presentation drain timed out");
                if(quiet) {
                    quiet->write(std::filesystem::path(argv[3]),media,*presenter,deadline_rebases,
                        sound.stats.cycles,origin,workload_done,workload_output);
                } else if (playback) {
                    std::ofstream sound_log(std::filesystem::path(std::wstring(argv[3]) + L".sound.txt"));
                    sound_log << "cycles=" << sound.stats.cycles << "\ncommands=" << sound.stats.commands
                              << "\nfifo1_loads=" << sound.stats.loads[0]
                              << "\nfifo2_loads=" << sound.stats.loads[1]
                              << "\nfifo1_transitions=" << sound.stats.transitions[0]
                              << "\nfifo2_transitions=" << sound.stats.transitions[1]
                              << "\nclock_stretch_cycles=" << sound.stats.stalls
                              << "\nclipped_channel_samples=" << media.output_stats().clipped_samples
                              << "\ndeadline_rebases=" << deadline_rebases
                              << "\nbusy_slot_waits=" << workload_output.busy_slot_waits
                              << "\nbusy_slot_wait_ms=" << workload_output.busy_slot_wait_ms
                              << "\ncompletion_wait_timeouts=" << workload_output.completion_wait_timeouts
                              << "\nobserved_empty_queue_events=" << workload_output.observed_empty_queue_events << '\n';
                    sound_log << "high_resolution_timer=" << waiter.high_resolution << '\n';
                    std::wofstream display_log(
                        std::filesystem::path(std::wstring(argv[3]) + L".display.txt"));
                    display_log << L"Direct3D 11 worker; flip discard; vsync 1; maximum latency 1; two pending snapshots\n"
                                << presenter->device_name() << L'\n'
                                << L"Legacy CSV paint_ms/paint_interval_ms describe producer enqueue calls.\n"
                                << L"Actual worker Present returns are in the .presents.csv sidecar.\n";
                    presenter->write_telemetry(std::filesystem::path(std::wstring(argv[3])+L".presents.csv"));
                    profile.flush();
                    if (!profile)
                        throw std::runtime_error("Failed writing playback log");
                } else if (!captured_data) {
                    if(!runtime.no_save)sr::save(runtime.nvram);
                }

#else
                }
                worker.stop();
                if(rf_audio)rf_audio->drain();
                media.drain();
                if(!runtime.no_save)sr::save(runtime.nvram);
#endif
                if(rf && !presenter->drain())throw std::runtime_error("RF presentation drain timed out");
                rf_recording.finish();
                if(rf_metrics.is_open()) {
                    rf_metrics.close();
                    if(!rf_metrics)throw std::runtime_error("Cannot finish Windows RF metrics");
                }
                presenter.reset();
                sr::connect_sound(nullptr);
            }
        }
        return 0;
    } catch (const std::exception &e) {
        std::cerr << e.what() << "\n";
        return 1;
    }
}
