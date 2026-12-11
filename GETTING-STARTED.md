# Getting started

## Download and install

Choose the binary for Windows x64, Ubuntu 24.04 x64, or Raspberry Pi 4 running
64-bit Batocera 43.1. Follow the [binary installation guide](docs/BINARY-DISTRIBUTION.md)
for the download, required libraries, and where to extract the package.

## Asset checklist

Open the `assets` folder beside the executable. The package includes the bezel.
Create `roms` and `video`, extract your ROM files into `roms`, and copy your
indexed MP4 into `video` using the filename below. Match the capitalization on Linux.

```text
assets/
  roms/                             Original named ROM/PROM files
  frontal/frontal-hd.bmp            Supplied procedural bezel; custom HD artwork may replace it
  video/StarRider_Indexed.mp4       Indexed H.264/AAC MP4 with embedded field records
  NVRAM.BIN                         Optional original 1024-byte settings seed
```

Required gameplay ROMs: `R30U8.CPU`, `R31U15.CPU`, `R32U26.CPU`,
`rom_34.u45`, `rom_35.u52`, `R25U46.ROM`, `R27U11.ROM`, `u10.82s137`,
and graphics ROMs `R1U4.ROM` through `R19U13.ROM` in the original numbering:
odd R numbers use U4..U13; even R numbers use U19..U27.
The [loader](src/shared/core.cpp) and [sound loader](src/shared/sound_board.cpp)
define the accepted names and sizes. Do not assume another ROM set's filenames
are interchangeable.

See [media requirements](docs/PRODUCTION-VIDEO.md) for the indexed MP4 profile.

## First launch

From the folder containing the executable, use the [launch command for your platform](docs/BINARY-DISTRIBUTION.md#game-files-and-first-launch).
To customize settings, copy the packaged `starrider.conf.example` to
`starrider.conf` in that folder. Set `assets = assets` for the layout above.
Commented options show their defaults. To change one, remove its leading
`#`, edit the value and save the file before launching.

The first launch fast-forwards through startup to **ALL SYSTEMS GO** and
saves a checkpoint for later launches. If you see **FACTORY SETTINGS RESTORED**,
hold **W** (Advance) briefly and release it to enter attract mode.

Press **3** to insert a coin and **1** to start. Steer with **Left** and
**Right**, accelerate with **Up**, brake with **Down**, and press **Z** for
turbo. **Escape** exits and saves your settings. For a cabinet or gamepad,
see the [control mapping reference](#control-mapping-reference).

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
capabilities; run it with `--config starrider.conf --test-inputs` to inspect
raw axes and mapped inputs without ROMs/media. SDL can inspect joysticks without a display using `--video-driver none`.

Run these commands from the extracted package folder.

```powershell
# Windows: WinMM device IDs, names and capabilities
.\starrider.exe --no-config --list-devices
```

```sh
# Linux: SDL indices, names, GUIDs, paths and capabilities
./starrider --no-config --list-devices
# Linux over SSH / without a graphical session
./starrider --no-config --video-driver none --no-audio --list-devices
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

## EmulationStation integration

ES launches the standalone emulator; its controller setup does not replace
Star Rider's own input bindings. Configure and test the game directly first.
These steps use the classic ES `es_systems.cfg` / `gamelist.xml` format.
Config locations, custom-system support and theme elements vary between ES
forks; use your frontend's documented custom-system location rather than
overwriting its supplied system list. The Linux installer supports the layouts
below; Windows setup is manual.

### Automatic registration on Linux

The Batocera and RetroPie source installers register the system and copy the
launcher and text XML metadata. For another compatible ES installation,
exit ES and run the generic installer from the source tree (replace these paths):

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
exec ./starrider --config /home/arcade/games/StarRider/starrider.conf
```

Windows launcher example, saved as `Star Rider.cmd` (adjust the extracted package location):

```bat
@echo off
cd /d C:\Games\StarRider
if errorlevel 1 exit /b 1
".\starrider.exe" --config "C:\Games\StarRider\starrider.conf"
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

## Build from source (optional)

Use a source build to develop the emulator or target another supported Linux
environment. Run the build scripts from the repository root and choose Release
for normal play.

### Windows

Follow the [Windows prerequisites and build instructions](docs/WINDOWS-HOST.md#prerequisites)
to install the MSVC toolchain and FFmpeg development SDK and build the executable.

### Non-SBC fully featured Linux

The [native Linux build guide](docs/LINUX-HOST.md#build-and-select-backends)
covers development packages, compilation and launch. For a system-wide install,
see the [standalone installation profile](docs/LINUX-INSTALL.md).

### SBC / Raspberry Pi Linux

On Raspberry Pi OS, use the native Linux build instructions above. For RetroPie
or another EmulationStation layout, choose the corresponding [installation profile](docs/LINUX-INSTALL.md).
On Batocera, follow the [compiler setup](docs/BATOCERA-BUILD-SETUP.md#native-compiler-on-batocera)
and [native build instructions](docs/LINUX-HOST.md#native-batocera-build).

## Development tools

- Indexed replay, recording and field metrics are available in both Release and
  Debug. See [indexed LaserDisc media options](docs/OPTIONS.md#indexed-laserdisc-media-both).
- For headless playback and the asset-backed decoder and audio checks, see the
  [host validation guide](docs/HOST-INTERFACES.md#validation).
- The [Windows development check](docs/WINDOWS-HOST.md#development-commands)
  verifies Direct3D pixel readback in Debug builds.
- **Compiler troubleshooting:** `STARRIDER_ENABLE_IPO=OFF` (Windows script:
  `-EnableIPO:$false`) disables link-time optimization. Keep normal Release
  defaults unless diagnosing a toolchain problem.

Device listing and `test-inputs` remain available in Release and need no game
assets. Linux `prepare-ahead`, worker affinity, display/audio settings and axis
calibration are ordinary runtime controls, not alternate emulation models.
