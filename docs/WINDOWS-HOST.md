# Windows configuration and controls

See the grouped [command-line and config reference](OPTIONS.md) for all options,
platform differences and immediate `--help` / `/?` usage.

The D3D11/WASAPI host reads `./starrider.conf` automatically, just like the SDL
host. Select another file with `--config FILE`, or disable loading with
`--no-config`. Use [starrider-windows.conf](../starrider-windows.conf) as the
commented Windows defaults template; select it explicitly or copy it to
`starrider.conf` in the working directory. The SDL defaults template documents
its backend-specific options separately.

Windows starts in borderless fullscreen on the window's monitor by default, using the current desktop resolution. The centered view retains a 4:3 aspect ratio, with black side bars on wider displays (or top/bottom bars on narrower displays). Set `fullscreen = off` in the configuration or pass `--fullscreen off` for a resizable window; its default client size is 640x480. The disc/bezel calibration remains 640x480. D3D11 samples
the separate native overlay directly into the current centered 4:3 viewport
using fractional coverage, with black borders in other client shapes.
This fullscreen default and Alt+Enter behavior are Windows-only; they are not implemented in the SDL/Linux host. Alt+Enter toggles borderless fullscreen and the resizable window, restoring its previous size and position. Holding the shortcut does not repeatedly toggle. Window resizing updates coverage at draw time. Legacy 640x520 bezel artwork
is converted once when loaded. Optional `frontal/frontal-hd.bmp` takes precedence
over `frontal.bmp`; the presentation worker caches its scaled pixels and GPU
texture until the fitted viewport size or artwork changes. See
[display composition](DISPLAY-COMPOSITION.md).

Disc video uses `--video-filter auto|cubic|bilinear|none`, also available as the
`video-filter` config key. Windows auto uses cached full cubic; none restores
the original CPU expansion and nearest selection and is never the default.
See [production sampling and standalone media status](PRODUCTION-VIDEO.md).


```powershell
./Start-StarRider.ps1 -Options '--help'  # No assets required
build/Release/starrider.exe --config starrider-windows.conf --assets C:/games/starrider/assets
./Start-StarRider.ps1 -ConfigFile ./my-cabinet.conf
./Start-StarRider.ps1 -AssetDirectory C:/games/starrider-assets -Options '--fullscreen','off'  # Optional windowed view
./Start-StarRider.ps1 -ConfigFile ./my-cabinet.conf -Options '--no-save','--frames','120'
```

An explicit launcher `-AssetDirectory` overrides configured assets. With
`-ConfigFile`, omit `-AssetDirectory` to use the file's asset setting. Without
`-ConfigFile` the launcher preserves its existing asset-directory argument.
Native executable CLI settings always override config settings regardless of
argument order. Boolean CLI switches accept `=on` and `=off`; config uses
`option-name = value`. Values are literal text without quotes/escapes or inline
comments. Only whole-line `#` comments are recognized. Paths resolve against the
working directory. NVRAM defaults retain the existing asset-directory behavior:
read `NVRAM-modern.bin`, otherwise `NVRAM.BIN`, and write `NVRAM-modern.bin`.
An explicit `nvram` selects a single file; `no-save` suppresses writes.

## Build from Visual Studio Code

Use VS Code with **MSVC, CMake and MSBuild**. No full Visual Studio IDE, Ninja,
or GNU Make is required. VS Code extensions do not include a compiler or Windows
SDK. See Microsoft's [VS Code MSVC setup](https://code.visualstudio.com/docs/cpp/config-msvc)
and [Build Tools components](https://learn.microsoft.com/en-us/visualstudio/install/workload-component-id-vs-build-tools).

### Prerequisites

1. Install VS Code. Microsoft **C/C++** (`ms-vscode.cpptools`) and **CMake Tools**
   (`ms-vscode.cmake-tools`) provide editing and CMake integration. These
   extensions are optional for the terminal commands below.
2. Install standalone **Build Tools for Visual Studio**, selecting **Desktop
   development with C++**, x64/x86 MSVC tools, a Windows SDK, and **C++ CMake
   tools for Windows**. MSBuild is included; a paid Visual Studio IDE edition
   is unnecessary.
3. Install Python from the official [Python Windows downloads](https://www.python.org/downloads/windows/)
   page. Choose a stable Python 3.11+ **Windows installer (64-bit)** and enable
   its PATH option so `python --version` works in a new terminal. This also
   supports the separate media preparation workflow in the README. Use the
   regular installer rather than the embeddable package.
4. Obtain an **FFmpeg 6+ x64 shared development SDK** with matching `include/`,
   `lib/` and `bin/` directories and MSVC-compatible import libraries. A package
   containing only `ffmpeg.exe` is insufficient. Keep headers, libraries and DLLs
   at matching versions and architectures.
   The [official FFmpeg download page](https://www.ffmpeg.org/download.html)
   links to Windows builds by BtbN. FFmpeg itself distributes source, so these
   binaries are third-party builds linked by the project, not an official
   FFmpeg binary SDK. For an FFmpeg 8.1 development SDK, download
   [BtbN FFmpeg 8.1 win64 LGPL shared development package](https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip)
   from the [BtbN release page](https://github.com/BtbN/FFmpeg-Builds/releases/latest).
   Extract the ZIP and point `-FFmpegRoot` at the directory containing
   `include/`, `lib/` and `bin/`, not the ZIP or its parent directory. Select
   **win64 LGPL shared**, not a static, ARM64 or master build. The rolling
   download can change within the 8.1 branch; it is not a byte-pinned copy of
   a particular SDK build.

### Build, test and run

Open the C++ repository root in VS Code: the directory containing `CMakeLists.txt`
and `Build-StarRider.ps1`.  In its integrated
PowerShell terminal, substitute your SDK and asset paths:

```powershell
python --version
./Build-StarRider.ps1 -Configuration Release -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
./Start-StarRider.ps1 -Configuration Release -AssetDirectory C:/games/starrider-assets
```

The script finds CMake on PATH, otherwise locates the CMake installed with Build
Tools through `vswhere`. With a fresh build directory and no generator override,
CMake's Windows default selects a Visual Studio generator. `cmake --build`
invokes MSBuild without opening the IDE. The script runs CTest after building.
Output is `build/Release/starrider.exe`, with the SDK's FFmpeg DLLs copied beside
it. This generator-based workflow does not require a developer shell.

For a source-only build and checks without game data:

```powershell
./Build-StarRider.ps1 -Configuration Release -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory ''
```

Use `-Configuration Debug` for development. The script also builds the explicit
`starrider_diagnostics` target and runs the Debug test selection. Supply assets
to include ROM/media integration checks. Gameplay requires separately supplied
ROMs and the [indexed MP4](../README.md#indexed-laserdisc-media). Only the
legacy player needs separate media sidecars.

An existing `build/` cache retains its generator, architecture and selected
Visual Studio installation. When changing these, rename the old build directory
before configuring again. Clear an inherited `CMAKE_GENERATOR` environment
override if it selects Ninja or Make. For explicit x64 selection, configure a
fresh `build/` first. For 2026 Build Tools, with CMake 4.2+ on PATH:

```powershell
cmake -S . -B build -G 'Visual Studio 18 2026' -A x64 -DFFMPEG_ROOT=C:/tools/ffmpeg-sdk
./Build-StarRider.ps1 -Configuration Release -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
```

Use `Visual Studio 17 2022` for 2022 Build Tools. CMake 3.20 is the project minimum,
but a newer generator can require newer CMake. The .NET SDK's MSBuild alone does
not replace the C++ workload and Windows SDK.

For optional CMake Tools integration, select an MSVC x64 kit and Visual Studio
generator, then configure the same FFmpeg and asset cache paths. Use the repository
script for the complete Debug diagnostic build/test sequence. The C/C++ extension's
single-file build command cannot build this multi-target CMake project.

## Shared execution and pacing

The shared field worker owns both emulated CPUs and peripherals. The foreground
prepares a captured field's pixels and PCM while the next field executes; it
retains Win32 input and device ownership. The existing D3D worker independently
owns DXGI waits. No board field is replaced by either worker handoff.

The shared pacer assigns rational presentation-release targets after the first
picture/PCM preparation, with the existing 100 ms Windows suspension-recovery
threshold. Targets describe host submission, not physical display completion.
Native waitable timers, D3D visual replacement and WASAPI buffer ownership
remain backend responsibilities. See [shared contracts](HOST-INTERFACES.md).

Link-time optimization is enabled by default for optimized configurations:

```powershell
./Build-StarRider.ps1 -Configuration Release
# Optional toolchain troubleshooting/comparison build:
./Build-StarRider.ps1 -Configuration Release -EnableIPO:$false
```

The equivalent CMake opt-out is `-DSTARRIDER_ENABLE_IPO=OFF`. An existing CMake
cache retains its explicit selection; use `-DSTARRIDER_ENABLE_IPO=ON` to migrate
an older non-IPO build directory. Unsupported toolchains fail configuration with
the capability check's diagnostic and the opt-out command.
This enables IPO consistently across project libraries and executables in Release,
RelWithDebInfo and MinSizeRel. An isolated instrumented comparison can additionally
set `-DCMAKE_INTERPROCEDURAL_OPTIMIZATION_DEBUG=ON` and optimized Debug compiler
flags; those timings must be identified as diagnostic-build measurements.

## Inputs

Windows keeps its keyboard-only defaults. `--list-devices` lists connected
WinMM joystick IDs/names; `--test-inputs` opens an input inspection window without
ROMs or media. Use `--frames N` to bound inspection or gameplay.

```text
joystick = panel=index:0
steering-axis = none
drive-axis = none
bind = turbo=button:panel:0&!key:Left Shift
bind = test=button:panel:0&key:Left Shift
bind = left=hat:panel:0:left
bind = right=hat:panel:0:right
bind = up=key:W
bind = down=key:S
bind = quit=key:Left Shift&key:Escape
```

Every digital action, including the steering/throttle ramp controls, accepts
keyboard, button, axis-threshold, POV-hat or mouse sources. `&` combines
simultaneous conditions; `!` requires release, preventing a shifted command
from also triggering its ordinary action. `none` clears an action. The first
binding for an action replaces defaults; subsequent bindings add alternatives.
CLI bindings replace all config alternatives for that action only.

Letters/digits, function keys F1..F24 and common named keys are supported.
`key:vkNN` selects any Windows virtual-key code (decimal 0..255), including
keys without a friendly name. Generic and left/right Shift/Ctrl/Alt are
available. Keys are sampled via Win32 keyboard state; a very short press entirely
between samples can be missed, as in the prior keyboard host.

WinMM selectors are `auto`, `none`, `index:N` or `name:NAME[#N]` (zero-based
occurrence). Raw button indices are 0..31; hat 0 is the device POV, including
diagonals. Axis indices use WinMM slots X/Y/Z/R/U/V (0..5). Available hardware
features depend on its Windows driver. Linux GUID/by-id selectors are host
specific and are rejected on Windows. WinMM controller names/IDs are not claimed
to match SDL enumeration or raw input indices across operating systems.

Absolute steering/throttle and combined forward-throttle/backward-brake inputs
use the shared calibration and cabinet encoder conversion. Their Windows raw
axis ranges normalize to signed 16-bit before calibration. Digital ramp controls
override the corresponding absolute input while held. Focus loss/disconnection
neutralizes established absolute axes and releases digital controls; explicitly
select `background-input = on` to sample while unfocused.

Windows mouse bindings use desktop cursor deltas and buttons 1..5 (left, middle,
right, X1, X2). They are not captured relative raw-mouse/spinner input. D3D11
presentation and WASAPI quad audio retain their native implementation. SDL renderer,
backend, audio-device/buffer, scaling/vsync and mouse-grab options are rejected
by this host rather than silently ignored. Window size, desktop fullscreen,
audio disable, NVRAM path/saving and bezel state are configurable.

## Development commands

Every existing Windows Debug command is documented as a commented config key in
the template, including replay modes and playback supplements. Select one mode
per layer. A CLI mode replaces the configured mode; a different mode clears its
old playback supplements. CLI supplements override the corresponding config
value. Release continues to reject diagnostic settings and excludes the modes'
implementations.

The Windows control checks use the actual binding evaluator with explicit
sampled snapshots to verify arbitrary keys/buttons/hats, modifier suppression,
axis overrides/calibration, focus/disconnect, exit and bezel edges. A live
bounded input-window smoke check verifies startup/event-loop integration.
Physical Windows controller validation remains hardware-dependent.

## Input sampling and response measurements

The frontend acquires the next field's controls after releasing the current
picture and PCM. This avoids retaining an early input snapshot throughout the
current field's rendering and pacing wait. Startup and non-redrawing diagnostic
paths still submit their next input explicitly. CPU/peripheral timing and the
ROM's steering-buffer delay are independent of this host scheduling policy.
Later sampling reduces compute overlap, so assess preparation headroom and output
cadence alongside input age. Expensive diagnostic CPU pixel captures can consume
margin that is available in normal layered-GPU playback.

Software latency captures must join control acquisition, worker computation,
enqueue and presentation by field ID. `tools/input_latency_analyze.py` reads a
QPC-frequency metadata JSON with companion `.latency.csv` and `.presents.csv`
files and reports distributions from software acquisition to Present API return.
It rejects duplicate field IDs and reports missing equivalence metadata. Present
return is not a scanout or photon timestamp; physical controller and display
latency require separate measurements. A disabled pixel capture supplies no
evidence of pixel equality, even if its placeholder hashes match.

Mute the native playback endpoint before launching interactive game tests. For
audio-output validation, retain native rendering and mute its output rather than
disabling the audio path; verify mute before each launch and restore the previous
setting after the test applications have exited.
