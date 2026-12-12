# Windows configuration and controls

Star Rider reads `starrider.conf` from the working directory. Start with the
[Windows sample](../starrider-windows.conf) or the `starrider.conf.example`
in your download. Select another file with `--config FILE` or skip it with
`--no-config`. Command-line options override the file.

Windows starts in borderless fullscreen at your desktop resolution. Press
**Alt+Enter** to switch between fullscreen and a resizable window. To start
in a window, set `fullscreen = off`. The window starts at 640×480 and the
picture stays centered at 4:3 as you resize it.

The [foreground filter](OPTIONS.md#foreground-filter) softens riders and text
by default. Set `foreground-filter = off` in the config file or pass
`--foreground-filter off` for sharp edges. Adjust `foreground-sigma-x` and
`foreground-sigma-y` to change the horizontal and vertical spread.

Star Rider prefers `frontal\frontal-hd.bmp` when both bezel sizes are present.
See [display composition](DISPLAY-COMPOSITION.md) for scaling details and
[configuration options](OPTIONS.md) for the full list of settings.

Star Rider loads `NVRAM-modern.bin` from the asset folder, falling back to
`NVRAM.BIN`. It saves changes to `NVRAM-modern.bin`. Use `nvram` to choose
another file or `no-save = on` to disable writes.

## Build from source

### Prerequisites

1. In [Build Tools for Visual Studio](https://learn.microsoft.com/en-us/visualstudio/install/workload-component-id-vs-build-tools),
   select **Desktop development with C++**, the x64 MSVC tools, a Windows SDK
   and **C++ CMake tools for Windows**. Use CMake 3.20 or later with support
   for your Visual Studio version.
2. Install [64-bit Python 3.11 or later](https://www.python.org/downloads/windows/)
   and add it to PATH.
3. Extract an FFmpeg 6 or later x64 shared SDK with MSVC import libraries,
   such as the [FFmpeg 8.1 shared build](https://github.com/BtbN/FFmpeg-Builds/releases/download/latest/ffmpeg-n8.1-latest-win64-lgpl-shared-8.1.zip).
   Set `-FFmpegRoot` to the folder containing `include`, `lib` and `bin`.

### Build, test and run

Open PowerShell in the repository root and substitute your SDK and asset paths.

```powershell
.\Build-StarRider.ps1 -FFmpegRoot C:\tools\ffmpeg-sdk -AssetDirectory C:\games\starrider-assets
.\Start-StarRider.ps1 -AssetDirectory C:\games\starrider-assets
```

The build script runs CTest and places `starrider.exe` and the FFmpeg DLLs in
`build\Release`. To build and test without game files, pass `-AssetDirectory ''`
to the build script. Playing requires [ROMs and an indexed MP4](../GETTING-STARTED.md#asset-checklist).

To use the assets listed in a config file, run
`.\Start-StarRider.ps1 -ConfigFile .\starrider.conf`. An explicit
`-AssetDirectory` overrides that setting.

For development, `-Configuration Debug` builds `starrider_diagnostics` and runs
the Debug tests. If you change the generator, architecture or Visual Studio
installation, rename the old `build` directory before rebuilding.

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

In a Debug build, run `starrider --no-config --presentation-check` to verify
Direct3D pixel readback with synthetic images. Indexed replay, recording and
field metrics also work in Release builds.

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
