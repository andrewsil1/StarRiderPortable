# Getting started

## Download and install

Follow the [binary installation guide](docs/BINARY-DISTRIBUTION.md) for Windows x64,
Ubuntu 24.04 x64, or Raspberry Pi 4 running 64-bit Batocera 43.1.
You'll need your own Star Rider ROMs and [indexed LaserDisc MP4](docs/PRODUCTION-VIDEO.md).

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
For exact file sizes, see the [game](src/shared/core.cpp) and
[sound](src/shared/sound_board.cpp) ROM loaders.

## First launch

Open a terminal in the folder containing the executable and run the
[launch command for your system](docs/BINARY-DISTRIBUTION.md#game-files-and-first-launch).

The first launch fast-forwards through startup to **ALL SYSTEMS GO** and
saves a checkpoint for later launches. If you see **FACTORY SETTINGS RESTORED**,
hold **W** (Advance) briefly and release it to enter attract mode.

Press **3** to insert a coin and **1** to start. Steer with **Left** and
**Right**, accelerate with **Up**, brake with **Down**, and press **Z** for
turbo. **Escape** exits and saves your settings. For a cabinet or gamepad,
see the [control mapping reference](#control-mapping-reference).

## Control mapping reference

### Config rules and device discovery

To save your preferences, copy `starrider.conf.example` to `starrider.conf`
beside the executable. Set `assets = assets` for the layout above.
Commented settings show the defaults. Remove the leading `#` to change a value.

- Write one `option = value` per line. Leave paths unquoted and put comments on separate lines.
- Relative paths start in the folder where you launch Star Rider. Use absolute paths if you launch from several locations.
- Star Rider reads `starrider.conf` from the working directory. Use `--config FILE` to select another file. Command-line options override the file.

See the [Windows](starrider-windows.conf) and [Linux](starrider.conf) samples
for platform defaults. Run the following commands from the extracted folder
to find your controller. Use `--test-inputs` to check the mapping without game files.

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

Use `down` for the brake.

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

Digital controls override the corresponding axes while held. Unplugging a
controller resets its axes to neutral. Losing window focus releases inputs
unless you enable background input.

Check direction, center, full travel and buttons in the game's control test.
See [cabinet calibration](docs/CABINET-CONTROLS.md) for encoder setup.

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

Set up your controls in Star Rider. EmulationStation (ES) uses its own bindings
for menu navigation.

The [Linux source installer](docs/LINUX-INSTALL.md) can register Star Rider
automatically on Batocera, RetroPie and other compatible systems.
For a downloaded package, use the manual steps below. They use the classic
`es_systems.cfg` and `gamelist.xml` format.

### Manual registration on Windows or Linux

1. Exit ES and back up your system list. Create a `starrider` folder in your ROM directory.
2. Save the launcher for your system in that folder. Adjust the paths to match your installation.
3. Copy [gamelist.xml](packaging/batocera/gamelist.xml) into the same folder.
4. Add the `<system>` entry below to your existing `<systemList>`.
5. Restart ES and select **Star Rider**.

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

### Theme

A text-only [generic theme](packaging/emulationstation/theme.xml) is supplied.
Optional game artwork must be provided and configured separately. The
[Batocera system XML](packaging/batocera/es_systems_starrider.cfg) contains
distribution-specific paths and emulator registration.

## Build from source (optional)

Run the build commands from the repository root. Choose Release for normal play.

- [Windows](docs/WINDOWS-HOST.md#prerequisites)
- [Desktop Linux and Raspberry Pi OS](docs/LINUX-HOST.md#build-and-select-backends)
- Batocera requires [compiler setup](docs/BATOCERA-BUILD-SETUP.md#native-compiler-on-batocera) before the [native build](docs/LINUX-HOST.md#native-batocera-build).
- [Linux and RetroPie installation profiles](docs/LINUX-INSTALL.md)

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
