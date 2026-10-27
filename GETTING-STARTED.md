# Getting started

Run commands from the cloned repository root: the directory containing
`CMakeLists.txt`, `tools/`, and this file.
Build **Release** for normal play. The build uses the vendored MAME CPU backend.

- [Windows](#windows)
- [Non-SBC fully featured Linux](#non-sbc-fully-featured-linux)
- [SBC / Raspberry Pi Linux](#sbc--raspberry-pi-linux)
- [EmulationStation integration](#emulationstation-integration)
- [Control mapping reference](#control-mapping-reference)
- [Development and alternate code paths](#development-and-alternate-code-paths)

## Windows

### 1. Acquire and place assets

Obtain your own Star Rider ROMs and original `StarRider_Xvid.avi` laserdisc
capture. These are not included in the clone;
this repository provides no asset downloader. Copy the supplied original
`artwork/frontal-hd.bmp` into the asset directory's `frontal/` folder.
Windows builds and Linux installation supply this default if no HD bezel
is already present. See [artwork provenance](artwork/PROVENANCE.md).
The supported input is the
760x488, 30000/1001-fps capture with 31,961 decoded frames. Preserve the
original emulator's asset names and directory layout; see the
[asset checklist](#asset-checklist).

Use an external directory such as `C:/games/starrider-assets`. Install
Python 3.11+ and FFmpeg/ffprobe
command-line programs on PATH, with libx264/AAC encoding and the filters
listed in the [media preparation instructions](docs/VIDEO-CLEANUP.md).
Prepare the video once into a fresh staging directory, while the game is closed.
Keep staging separate from an existing installation.
The single command generates the reference, final MP4 and matching sidecars:

```powershell
New-Item -ItemType Directory -Force C:/games/starrider-staging/video | Out-Null
python -m pip install -r tools/requirements-video-cleanup.txt
python tools/prepare_pattern_video.py D:/captures/StarRider_Xvid.avi C:/games/starrider-staging/video/StarRider_H264.mp4 --work-dir C:/games/starrider-cleanup-work
if ($LASTEXITCODE -ne 0) { throw 'Final media preparation failed' }
```

After successful structural verification, copy all five generated files from
`C:/games/starrider-staging/video/` into the fresh asset directory's `video/`
folder and review motion in the game. For an update, first retain the previous
complete bundle for rollback, close the game, then replace the complete bundle
together. Never mix sidecars from different conversions.

Once the converted, cleaned media and matching sidecars have been verified to
work in the emulator, the original AVI is no longer needed for play and may be
removed. Keep it only if you want to regenerate the conversion or sidecars later.

Playback uses `video-filter = auto`: cubic on Windows/x86 Linux, bilinear on
ARM Linux. Explicit `cubic`, `bilinear` and `none` are available; none restores
the original CPU expansion and nearest selection and is never the default.

### 2. Compile and install

Install Visual Studio **Build Tools** with Desktop development with C++,
x64 MSVC tools, Windows SDK, and C++ CMake tools. The full IDE is optional.
CMake must be 3.20+ and support your installed Visual Studio generator.
The host needs hardware Direct3D 11.

Obtain an **FFmpeg 6+ x64 shared development SDK**, with matching `include/`,
`lib/`, and `bin/` directories and MSVC-compatible import libraries. FFmpeg
command-line programs alone do not supply this SDK. See
[Windows dependency setup](docs/WINDOWS-HOST.md#prerequisites) for download guidance.

```powershell
./Build-StarRider.ps1 -FFmpegRoot C:/tools/ffmpeg-sdk -AssetDirectory C:/games/starrider-assets
```

This builds Release and runs its configured checks. The runnable installation
is `build/Release/`, including `starrider.exe` and copied FFmpeg DLLs; no
separate Windows installer is required. Keep the DLLs beside the executable.

### 3. Configure

Copy `starrider-windows.conf` to `my-starrider.conf`. Add or uncomment:

```ini
assets = C:/games/starrider-assets
fullscreen = desktop
```

Windows starts fullscreen by default; use `fullscreen = off` for a resizable
window. Configure speaker layout in Windows Sound settings. Windows maps the
game's quad output to that device, including stereo/headphone downmixing.
Keyboard controls work immediately. For controllers, use the
[mapping reference](#control-mapping-reference).

### 4. Run the game

```powershell
./Start-StarRider.ps1 -ConfigFile ./my-starrider.conf
```

Use `-ConfigFile` so the launcher honors the file's `assets` setting; an
explicit `-AssetDirectory` overrides it.

On the first launch, startup runs at accelerated speed up to the
**ALL SYSTEMS GO** screen and saves a cached game state used to substantially
speed up subsequent launches, provided that the cache remains valid.

With missing or invalid saved settings, the ROM displays **FACTORY SETTINGS
RESTORED � PRESS ADVANCE TO EXIT**. Hold **W** (default Advance) briefly, then
release it to continue into attract mode. On a cabinet, use its mapped Advance
control. Exit normally afterward to save the initialized settings; the original
`NVRAM.BIN` seed is optional.

Press **3** to insert coins, **1** to start, arrows to drive, **Z** for turbo,
and **Down** for brake.
Credit requirements depend on the ROM adjustments/NVRAM.
**Escape** exits and saves state; **Alt+Enter** toggles fullscreen on Windows.

## Non-SBC fully featured Linux

### 1. Acquire and place assets

Supply the same ROMs, artwork, and capture described in the
[asset checklist](#asset-checklist). Use an external directory, for example
`/home/arcade/games/starrider-assets` (replace `arcade` with your user).
You may copy a complete prepared media bundle from another machine.

To prepare it locally, install Python 3.11+, Python venv support, and
FFmpeg/ffprobe with the [required encoders and filters](docs/VIDEO-CLEANUP.md), then:

```sh
python3 -m venv .venv-media
. .venv-media/bin/activate
python -m pip install -r tools/requirements-video-cleanup.txt
mkdir -p /home/arcade/games/starrider-staging/video
python tools/prepare_pattern_video.py /path/to/StarRider_Xvid.avi /home/arcade/games/starrider-staging/video/StarRider_H264.mp4 --work-dir /home/arcade/games/starrider-cleanup-work
```

Continue only after conversion succeeds. Copy all five files from staging into
the asset directory's `video/` folder, then review motion in the game. For
updates, close the game and retain the previous complete bundle for rollback
before replacing all five files together.

Playback uses `video-filter = auto`: cubic on Windows/x86 Linux, bilinear on
ARM Linux. Explicit `cubic`, `bilinear` and `none` are available; none restores
the original CPU expansion and nearest selection and is never the default.

### 2. Compile and install

Use a native C++20 compiler, CMake 3.20+, Python 3, pkg-config, SDL2 2.24+
and FFmpeg 6+ development libraries (`avformat`, `avcodec`, `avutil`,
`swscale`, `swresample`). Headers and libraries must match the deployment OS.
On Debian-family systems with the SDL2/FFmpeg runtimes already installed:

```sh
python3 tools/install_linux_build_deps.py
sudo python3 tools/install_linux_build_deps.py --install
bash tools/build_linux.sh --assets /home/arcade/games/starrider-assets
ctest --test-dir build-linux-native -C Release --output-on-failure
```

The first command shows the dependency plan. The helper refuses runtime
upgrades or mismatched development packages; resolve an unsuitable OS/runtime
explicitly. Other distros need equivalent native development packages.

Run from `build-linux-native/`, or install the executable system-wide:

```sh
cmake -S . -B build-linux-native -DSTARRIDER_INSTALL_PROFILE=standalone
sudo cmake --install build-linux-native --config Release
```

The default prefix installs `bin/starrider` under `/usr/local`. Assets remain
usable at their external path; this profile does not register EmulationStation.
See [installation details](docs/LINUX-INSTALL.md) for custom prefixes and staging.

### 3. Configure

Copy `starrider.conf` to `my-starrider.conf`. Add:

```ini
assets = /home/arcade/games/starrider-assets
fullscreen = desktop
```

Start with automatic video/audio selection. If necessary, run
`build-linux-native/starrider --list-drivers` and `--list-devices`, then set
`video-driver`, `renderer`, `audio-driver`, or `audio-device` in the file.
Wayland/X11 use the current graphical session. For Windows WSL2/WSLg,
follow the [WSLg audio/session checks](docs/LINUX-HOST.md#wsl2-and-wslg) before launch. Linux defaults to the first
joystick's axis 0 for steering and axis 1 for combined throttle/brake;
[select and calibrate your controls](#control-mapping-reference).

### 4. Run the game

```sh
build-linux-native/starrider --config my-starrider.conf
```

For the prefix installation, use `starrider --config /absolute/path/to/my-starrider.conf`.

On the first launch, startup runs at accelerated speed up to the
**ALL SYSTEMS GO** screen and saves a cached game state used to substantially
speed up subsequent launches, provided that the cache remains valid.

With missing or invalid saved settings, the ROM displays **FACTORY SETTINGS
RESTORED � PRESS ADVANCE TO EXIT**. Hold **W** (default Advance) briefly, then
release it to continue into attract mode. On a cabinet, use its mapped Advance
control. Exit normally afterward to save the initialized settings; the original
`NVRAM.BIN` seed is optional.

Keyboard play uses **3** coin, **1** start, arrows (including **Down** for brake),
and **Z** turbo.
**Escape** exits and saves. SDL/Linux does not implement Windows' Alt+Enter shortcut.

## SBC / Raspberry Pi Linux

A **Raspberry Pi 4 or later** is recommended for acceptable gameplay performance.
Performance still depends on the OS, display backend and configuration.

### 1. Acquire and place assets

Use the same [asset checklist](#asset-checklist). Prepare the media on a desktop
using either workflow above, then copy the **whole bundle**, ROMs, and artwork
to the board, for example `/home/arcade/games/starrider-assets` on Pi OS or
`/userdata/starrider-assets` on Batocera. Conversion need not run on the SBC.

Playback uses `video-filter = auto`: cubic on Windows/x86 Linux, bilinear on
ARM Linux. Explicit `cubic`, `bilinear` and `none` are available; none restores
the original CPU expansion and nearest selection and is never the default.

### 2. Compile and install

The architecture and libraries must match the board; an x64 Windows/Linux
binary cannot run on ARM64. Pi OS needs the same compiler and minimum library
versions as desktop Linux. An OS with FFmpeg 5 does not meet the requirement.

On **Pi OS / RetroPie**, install dependencies using the desktop Linux steps,
then build and test:

```sh
bash tools/build_linux.sh --assets /home/arcade/games/starrider-assets --jobs 2
ctest --test-dir build-linux-native -C Release --output-on-failure
```

For RetroPie frontend integration, exit EmulationStation, then install for its
actual user/home (replace `/home/arcade`):

```sh
sudo bash tools/build_linux.sh --assets /home/arcade/games/starrider-assets --install --install-profile retropie --install-home /home/arcade
```

Plain Pi OS without EmulationStation can use the desktop standalone install.

On **Batocera**, first follow the [compiler provisioning recipe](docs/BATOCERA-BUILD-SETUP.md#native-compiler-on-batocera).
It creates a separate compiler root without replacing the board's runtime
libraries. An existing root may be selected with `STARRIDER_NATIVE_DEV_ROOT`.
See also [native build details](docs/LINUX-HOST.md#native-batocera-build).
Then, as root on the board:

```sh
bash tools/build_batocera_native.sh --assets /userdata/starrider-assets --install-dry-run
bash tools/build_batocera_native.sh --assets /userdata/starrider-assets --install
```

The wrapper obtains headers matching the board's existing SDL2/FFmpeg
libraries and checks the built executable under Batocera before deployment.
Internet access is needed for initial header-source acquisition. Do not use
another distro's SDK or replace Batocera's runtime libraries to make it build.

Frontend installs copy user-supplied assets, executable, config and launcher.
Updates preserve active config/NVRAM and back up replaced managed files.
They do not restart EmulationStation; restart it normally after installation.
See [installation layouts and prerequisites](docs/LINUX-INSTALL.md).

### 3. Configure

Edit the installed `starrider.conf`:

| Installation | Active configuration |
| --- | --- |
| Batocera | `/userdata/roms/ports/starrider/starrider.conf` |
| RetroPie | `/opt/retropie/configs/starrider/starrider.conf` |
| Plain Pi OS | Your own config copied from `starrider.conf` |

The frontend installer supplies deployment asset/save paths and fullscreen.
On updates, new defaults appear in `starrider.conf.dist`; your active file is
preserved. Map your actual devices using the reference below. The checked-in
[Picade profile](packaging/batocera/starrider.conf) is specific to that cabinet's
hardware and firmware programming.

Keep `video-driver = auto` initially. Use `wayland`/`x11` within that session;
`kmsdrm` needs direct DRM access with no compositor owning the display.
`prepare-ahead = on` optionally overlaps preparation but can add one field
(about 16.68 ms) of input latency; it is off by default, including on SBCs.
Build success alone does not establish playable performance on a given board.

### 4. Run the game

Select **Star Rider** in EmulationStation after its restart. For plain Pi OS,
launch `build-linux-native/starrider --config my-starrider.conf` from the
graphical session, as on desktop Linux. Use the mapped coin/start controls
and quit action; ordinary exit saves NVRAM.

On the first launch, startup runs at accelerated speed up to the
**ALL SYSTEMS GO** screen and saves a cached game state used to substantially
speed up subsequent launches, provided that the cache remains valid.

With missing or invalid saved settings, the ROM displays **FACTORY SETTINGS
RESTORED � PRESS ADVANCE TO EXIT**. Hold **W** (default Advance) briefly, then
release it to continue into attract mode. On a cabinet, use its mapped Advance
control. Exit normally afterward to save the initialized settings; the original
`NVRAM.BIN` seed is optional.

## EmulationStation integration

ES launches the standalone emulator; its controller setup does not replace
Star Rider's own input bindings. Configure and test the game directly first.
These steps use the classic ES `es_systems.cfg` / `gamelist.xml` format.
Config locations, custom-system support and theme elements vary between ES
forks; use your frontend's documented custom-system location rather than
overwriting its supplied system list. The Linux installer supports the layouts
below; Windows setup is manual.

### Automatic registration on Linux

Batocera and RetroPie installs above already register the system and copy the
launcher and text XML metadata. For another compatible ES installation,
exit ES and use the generic installer profile (replace these paths):

```sh
sudo bash tools/build_linux.sh --assets /home/arcade/games/starrider-assets --install \
  --install-profile emulationstation --install-home /home/arcade \
  --install-roms-dir /home/arcade/ROMs/starrider \
  --install-es-config /home/arcade/.emulationstation/es_systems.cfg
```

Use `--install-dry-run` in place of `--install` to review the plan first.
This installs the game under `~/.local/share/starrider`, the active config
under `~/.config/starrider`, and saves/logs under `~/.local/state/starrider`
for the selected user. It merges a `starrider` system into the selected XML
and places frontend files in the chosen ROM directory. Existing settings and
other systems are preserved. See [installation details](docs/LINUX-INSTALL.md)
for backups and supported layouts.

### Manual registration on Windows or Linux

1. Exit ES and back up its active system-list XML. Create a `starrider` folder
   under your frontend's ROM/game directory.
2. Create a launcher in that folder. It should set a known working directory
   and launch the native executable with an explicit config file. Keep assets,
   save paths, display and input settings in that config.
3. Copy [gamelist.xml](packaging/batocera/gamelist.xml) into the folder.
   Optional frontend artwork is supplied and configured separately by the user.
4. Add a system entry using the example below. Merge the `<system>` element
   into an existing `<systemList>`; do not replace entries for other games.
5. Restart ES normally and select Star Rider. If it is absent, check the
   configured folder, launcher extension, and ES log. If launch fails, test
   the launcher directly as the ES user.

Linux launcher example, saved as `Star Rider.sh` (make it executable with
`chmod +x 'Star Rider.sh'`):

```sh
#!/bin/sh
cd /home/arcade/games/StarRider || exit 1
exec ./build-linux-native/starrider --config /home/arcade/games/StarRider/my-starrider.conf
```

Windows launcher example, saved as `Star Rider.cmd` (adjust the clone location):

```bat
@echo off
cd /d C:\Games\StarRider
if errorlevel 1 exit /b 1
"build\Release\starrider.exe" --config "C:\Games\StarRider\my-starrider.conf"
```

Classic ES Linux system-list example:

```xml
<systemList>
  <system>
    <name>starrider</name>
    <fullname>Star Rider</fullname>
    <path>/home/arcade/ROMs/starrider</path>
    <extension>.sh</extension>
    <command>/bin/sh %ROM%</command>
    <platform>arcade</platform>
    <theme>starrider</theme>
  </system>
</systemList>
```

For Windows, change `path` to your frontend's Star Rider folder, `extension`
to `.cmd`, and `command` to `cmd.exe /c %ROM%`. Also change the supplied
`gamelist.xml` game path from `./Star Rider.sh` to `./Star Rider.cmd`.
Frontend launch-command
quoting can differ by fork; verify the launcher through your installed ES.

### Theme

A text-only [generic theme](packaging/emulationstation/theme.xml) is supplied.
Optional game artwork must be provided and configured separately. The
[Batocera system XML](packaging/batocera/es_systems_starrider.cfg) contains
distribution-specific paths and emulator registration.

## Asset checklist

Keep game data outside the clone. Directory names and ROM filenames are
case-sensitive on Linux. Extract assets rather than placing a ROM ZIP here.

```text
starrider-assets/
  roms/                             Original named ROM/PROM files
  frontal/frontal-hd.bmp            Supplied procedural bezel; custom HD artwork may replace it
  video/StarRider_H264.mp4
  video/StarRider_H264.mp4.frames
  video/StarRider_H264.mp4.biphase
  video/StarRider_H264.mp4.json       Retain preparation/provenance report
  video/StarRider_H264.mp4.biphase.json
  NVRAM.BIN                         Optional original 1024-byte settings seed
```

Required gameplay ROMs: `R30U8.CPU`, `R31U15.CPU`, `R32U26.CPU`,
`rom_34.u45`, `rom_35.u52`, `R25U46.ROM`, `R27U11.ROM`, `u10.82s137`,
and graphics ROMs `R1U4.ROM` through `R19U13.ROM` in the original numbering:
odd R numbers use U4..U13; even R numbers use U19..U27.
The [loader](src/shared/core.cpp) and [sound loader](src/shared/sound_board.cpp)
define the accepted names and sizes. Do not assume another ROM set's filenames
are interchangeable.

The MP4, `.frames`, and matching `.biphase` are required for ordinary playback.
Stop on preparation errors. Re-encoding the MP4 requires rerunning
`prepare_disc_data.py` against the original AVI; sidecars bind to its exact hash.
The media tool refuses to overwrite existing output: use a fresh destination
when regenerating. See the [full conversion reference](docs/VIDEO-CLEANUP.md).

## Control mapping reference

### Config rules and device discovery

Use `option = value`, one per line. Values have **no quotes, shell expansion,
or inline comments**; only whole-line `#` comments work. Use absolute asset/save
paths: relative paths resolve from the **working directory**, not the config's
directory. Built-in defaults apply first, then config, then CLI overrides.
Both hosts auto-load `./starrider.conf`; `--config FILE` explicitly selects one.

The complete option references are [Windows](starrider-windows.conf) and
[SDL/Linux](starrider.conf). User-facing settings cover assets/NVRAM, display,
audio, bezel, input bindings/calibration, buffering and worker placement.
Keep their separate Debug sections commented for Release play.

Run the executable with `--list-devices` to obtain real device identities and
capabilities; run it with `--config my-starrider.conf --test-inputs` to inspect
raw axes and mapped inputs without ROMs/media. On Windows the executable is
`build/Release/starrider.exe`; on Linux it is `build-linux-native/starrider`.
SDL can inspect joysticks without a display using `--video-driver none`.

Ready-to-run discovery commands (no assets or config required):

```powershell
# Windows: WinMM device IDs, names and capabilities
./build/Release/starrider.exe --no-config --list-devices
```

```sh
# Linux: SDL indices, names, GUIDs, paths and capabilities
./build-linux-native/starrider --no-config --list-devices
# Linux over SSH / without a graphical session
./build-linux-native/starrider --no-config --video-driver none --no-audio --list-devices
```

Use the reported index with `index:N`, or the exact name with `name:NAME#N`.
For duplicate names, `#0`, `#1`, etc. select successive matching devices in
enumeration order; these occurrences are not persistent hardware identities.
Linux GUID/path selectors offer additional ways to select the intended device.

Declare devices with `joystick = ALIAS=SELECTOR`:

| Host | Selectors |
| --- | --- |
| Both | `auto`, `none`, `index:N`, `name:EXACT NAME#N` |
| SDL/Linux additionally | `guid:GUID#N`, `path:/dev/input/by-id/DEVICE-event-joystick` |

Indices and optional name/GUID occurrences are **zero-based** (omitted occurrence
means 0). Prefer stable paths/GUIDs on Linux. Windows uses WinMM names/IDs;
these need not match Linux enumeration. `default=auto` is the built-in alias.

### Digital actions, buttons and hats

| Action | Keyboard default | SDL joystick default |
| --- | --- | --- |
| `left`, `right` | Left, Right (steering ramps) | — |
| `up`, `down` | Up (throttle ramp), Down (brake) | — |
| `turbo` | Z | Button 0 |
| `start1`, `start2`, `coin` | 1, 2, 3 | Buttons 2, 3, 4 |
| `test` | Q: Auto Up/Manual Down toggle | — |
| `advance` | W: service advance/entry | — |
| `reset` | E: high-score reset | — |
| `quit`, `bezel` | Escape, F1 | — |

**Brake is `down`.** The core applies it to both brake switch bits (`$30` of input port `$C986`).

Windows defaults are keyboard-only. Every action accepts these sources:

| Source syntax | Meaning |
| --- | --- |
| `key:NAME` | Key; e.g. `Space`, `Left Shift`, `F1` |
| `button:ALIAS:N` | Raw zero-based button (Windows 0..31) |
| `hat:ALIAS:N:left` | Hat direction: `up`, `down`, `left`, `right`; Windows has POV hat 0 only |
| `axis:ALIAS:N:neg` | Digital threshold on negative axis travel; `pos` selects positive |
| `mouse:N` | Mouse button (Windows 1..5) |
| `mouse-x:neg`, `mouse-y:pos` | Mouse movement direction; either axis accepts `neg`/`pos` |
| `none` | Clear this action |

SDL key names are scancode names; Windows also accepts `key:vkNN` for a decimal
virtual-key code. A diagonal hat satisfies both component directions. SDL raw
indices must exist on the device. `axis-threshold` defaults to 0.35 of raw
travel; `mouse-threshold` defaults to 1. Neither calibrates absolute axes.

Example digital stick/buttons (replace the selector with your real device):

```ini
joystick = panel=index:0
steering-axis = none
throttle-axis = none
drive-axis = none
bind = left=hat:panel:0:left
bind = right=hat:panel:0:right
bind = up=axis:panel:1:neg
bind = down=axis:panel:1:pos
bind = turbo=button:panel:0
bind = coin=button:panel:4
bind = start1=button:panel:2
bind = quit=button:panel:6&button:panel:7
```

The first `bind` for an action replaces **all** its defaults; repeat that action
to add alternatives, e.g. `bind = turbo=key:Z`. `&` requires simultaneous
sources; `!` requires release. Chords do not consume their components: use
`turbo=button:panel:0&!key:Left Shift` and
`test=button:panel:0&key:Left Shift` to separate ordinary and shifted actions.
Do not put spaces around the inner `=` or `&`.

### Absolute axes and calibration

Axis indices are device-specific. Windows slots are 0=X, 1=Y, 2=Z, 3=R,
4=U, 5=V. SDL exposes raw device indices. Inspect actual travel rather than
assuming an axis's physical purpose. Both hosts calibrate signed values in
`-32768..32767` (Windows normalizes hardware values first).

For a centered stick steering horizontally and driving vertically:

```ini
joystick = stick=index:0
steering-axis = stick:0
steering-calibration = -32768:0:32767
steering-invert = off
steering-deadzone = 0
throttle-axis = none
drive-axis = stick:1
drive-calibration = -32768:0:32767
brake-threshold = 0.35
```

Replace calibration numbers with measured **left:center:right** and
**forward:center:back** stops. Steering endpoints must be ascending; use
`steering-invert` to reverse it. Drive endpoints may be reversed. Steering maps
to 64 cabinet positions; forward drive maps to 16 throttle positions, center
releases throttle/brake, and backward travel stages the two brake switches.
Full combined-stick throttle/brake is reached at 90% travel.

For a separate pedal, replace the drive settings with:

```ini
drive-axis = none
throttle-axis = stick:1
throttle-calibration = -32768:32767
```

Throttle calibration is **released:full**; reverse endpoints for an inverted
pedal. Separate throttle and an explicit combined drive axis cannot coexist.
SDL defaults to `steering-axis = default:0` and `drive-axis = auto` (paired
vertical axis); Windows defaults both to `none`.

Held digital directions override their corresponding absolute inputs. Focus
loss releases controls and neutralizes established axes unless background input
is explicitly enabled; disconnection also neutralizes established axes.
A device programmed to output digital
directions cannot regain analog resolution through config alone. Check direction,
neutral, full travel and independent buttons in the ROM's control test; the
[cabinet calibration reference](docs/CABINET-CONTROLS.md) explains encoder
behavior and the limits of physical-cabinet equivalence.

### Settings and saved state

For ROM adjustments, Q selects Auto Up; press/release W for bookkeeping, then
W again for Game Adjustments. Z selects an adjustment, steering changes it,
and W exits. Operator settings are stored in NVRAM.

Windows saves `NVRAM-modern.bin` in the asset directory. Linux saves under
`$XDG_STATE_HOME/starrider/`, otherwise `$HOME/.local/state/starrider/`;
frontend installations set their own state path. Set `nvram = /absolute/file`
to choose another file (create its parent on Windows). `no-save = on` suppresses
writes without clearing existing settings. Preserve your save when updating.

## Development and alternate code paths

These are separate from normal emulator/control configuration. Leave them out
of the play config and use a separate development config with a **Debug** build.
Release rejects Debug options, even entries assigning them `off`.

- **Alternate timing/emulation paths:** Windows `no-inhibition` and
  the documented disc-data experiments. These
  compare emulation behavior; they are not normal speed or control adjustments.
- **Diagnostics:** replay/recorded inputs, traces, profiling/metrics, bounded
  playback audits, media/scene/presentation checks and headless test modes.
  See the separate Debug sections of the platform config templates and
  [Windows development commands](docs/WINDOWS-HOST.md#development-commands).
- **Compiler troubleshooting:** `STARRIDER_ENABLE_IPO=OFF` (Windows script:
  `-EnableIPO:$false`) disables link-time optimization. Keep normal Release
  defaults unless diagnosing a toolchain problem.

Device listing and `test-inputs` remain available in Release and need no game
assets. Linux `prepare-ahead`, worker affinity, display/audio settings and axis
calibration are ordinary runtime controls, not alternate emulation models.
