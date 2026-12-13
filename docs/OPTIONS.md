# Command-line and configuration reference

This reference covers the standalone emulator, not MAME. Options are grouped by
function. **Both** means Windows D3D11/WASAPI and SDL/Linux. **SDL** and **Windows**
identify host-specific options; unsupported options are errors, not ignored.
Debug-only options are unavailable in Release, RelWithDebInfo and MinSizeRel.

## Help and configuration

`starrider --help`, `starrider -h`, and `starrider /?` print a grouped console
summary and exit successfully before configuration loading, asset loading or
host/device initialization. An explicit help token anywhere in the argument
list takes priority over all other arguments, including missing values and
invalid config files. `--help=on` is equivalent; `--help=off` is not an early exit.
Do not use a bare help token as a path/value; prefix a relative path with `./`.
Dynamic-library dependencies must still be installed for the executable to load.
The PowerShell launcher also accepts `./Start-StarRider.ps1 -Options '--help'`
or `-Options '/?'` without assets/config validation; the executable must already
be built.

| Option | Meaning / default |
| --- | --- |
| `--assets DIRECTORY` or positional `ASSETS` | Game data root; unset by default. Required for gameplay, not help or device/input inspection. |
| `--config FILE` | Select config instead of `./starrider.conf`. An explicitly missing file is an error. |
| `--no-config` | Disable config loading. Last `--config` / `--no-config` wins. CLI-only. |
| `--help`, `-h`, `/?` | Immediate summary and exit. Config equivalent is `help = on`; unlike explicit CLI help it requires a valid config and merged settings. |

Built-in defaults apply first, then config, then CLI regardless of argument
order. Each config line is `option-name = value`, without the leading `--`.
Every option below has that config equivalent except `--config`, `--no-config`,
`-h`, `/?` and positional assets. No nested config files. Use separate arguments
for CLI values (`--frames 120`). Foreground and deinterlacing options also
accept `--name=value`. Boolean switches accept a bare flag or `=on` / `=off`.
In config files, those switches take
lowercase `on` or `off`. The `adaptive_fade` option takes `true` or `false`.
`--vsync` is a value option: use `--vsync on` or `vsync = on`.

UTF-8, optional BOM and CRLF are accepted. Option names and enum values are
case-sensitive. Leading/trailing whitespace is trimmed. Internal spaces and `#`
are literal; only whole-line `#` comments are supported. No quotes, escapes,
variable expansion or `~` expansion inside config values. Relative paths resolve
against the **working directory**, not the config directory. Quote paths in your
shell as usual. Repeated scalar values use the last value. Invalid config entries
report filename and line. Final calibration is validated after CLI overrides.

When you add a path setting, write the path after the `=`. For example,
`assets = /path/to/game-data` points to the folder containing `roms/`, `frontal/`
and `video/`. A line such as `assets =` is invalid. To leave a setting unset,
omit the line or put `#` at the beginning. If you omit `assets`, provide the
folder on the command line when you play. If you omit `nvram`, the emulator
uses its default save location.

See the commented [SDL template](../starrider.conf) and
[Windows template](../starrider-windows.conf) for detailed values and examples.

## State, startup and run duration (both)

| Option | Meaning / default |
| --- | --- |
| `--nvram FILE` | Persistent state file. Windows defaults to ASSETS/NVRAM-modern.bin, falling back to ASSETS/NVRAM.BIN for loading. SDL defaults to $XDG_STATE_HOME/starrider/NVRAM-modern.bin or $HOME/.local/state/starrider/NVRAM-modern.bin; explicit path or no-save needed if neither variable exists. |
| `--no-save` | Suppress NVRAM writes, not reads; default off. |
| `--startup-cache[=on\|off]` | Restore cached successful startup milestone; default on. Cache is beside active NVRAM as NVRAM-file.startup-cache. no-save or real-time-startup bypasses it. |
| `--real-time-startup` | Pace the complete startup rather than accelerate it; default off. Emulated board timing is unchanged. |
| `--frames N` | Exit after N interactive fields or input-inspection samples; integer 0..10000000, default 0/unlimited. SDL replay warmup is excluded; Windows diagnostic modes have separate run lengths. |

See [startup cache](STARTUP-CACHE.md). Windows explicit save parents must exist;
SDL creates missing save parents. An absent SDL save is seeded from asset NVRAM.

## Indexed LaserDisc media (both)

| Option | Meaning |
| --- | --- |
| --rf-media FILE | Indexed 720×524 H.264/AAC MP4 with embedded Star Rider field metadata. Use normal playback; on SDL select opengles2 or opengl. Settings and scores save to NVRAM on exit. |
| --rf-record FILE | Record consumed control inputs from a cold start. Requires a separate, explicitly named NVRAM path that does not already exist. |
| --rf-replay FILE | Play back a recorded control stream. |
| --rf-warmup N | Advance N replay fields before counting the run. Requires --rf-replay. |
| --rf-metrics FILE | Write field timing or picture diagnostics. Requires a bounded --frames run. |

Indexed replay, recording and metrics require `--no-save`.
Normal indexed playback can use the startup checkpoint cache.

### Deinterlacing

Use these options on Windows and SDL. Set the corresponding keys in the config
file or pass command-line options to override them for one run. The headless
host accepts the same command-line options after `ASSETS FIELDS [RF_REPLAY]`.

| Command line | Config key | Values and behavior |
| --- | --- | --- |
| `--deinterlace_mode MODE` | `deinterlace_mode` | `matched-weave` by default. Weaves two fields from the same picture using the latest steering geometry for both. `rolling-weave` updates one field at a time and retains the other field with its original geometry. |
| `--rolling_gain GAIN` | `rolling_gain` | `0.0` through `1.0`, default `0.8`. Controls the retained field’s linear-light gain in rolling weave. `0.0` makes it black and `1.0` keeps full brightness. |
| `--adaptive_fade true\|false` | `adaptive_fade` | Defaults to `false`. When `true`, rolling weave raises the retained field’s gain toward full brightness once the picture and geometry settle. |

`rolling_gain` and `adaptive_fade` affect only `rolling-weave`.

## Display and overlays

| Option | Host | Meaning / default |
| --- | --- | --- |
| `--size WIDTHxHEIGHT` | Both | Client size; lowercase x, each dimension 64..16384. Default 640x480. SDL exclusive mode also uses this size. |
| `--fullscreen off\|desktop\|exclusive` | Both | Default desktop on both hosts. Exclusive mode is available on SDL. Desktop uses the desktop resolution, preserving centered 4:3. |
| `--no-bezel` | Both | Initially hide bezel; default off. F1 toggles at runtime. |
| `--video-driver NAME` | SDL | Default auto preserves SDL environment. Examples wayland, x11, kmsdrm. none is only for list-devices/test-inputs. |
| `--renderer NAME` | SDL | Default auto; examples opengles2, opengl, software. Availability depends on SDL/build. |
| `--display INDEX` | SDL | Display index 0..63, default 0; inspect with list-devices. |
| `--drm-device INDEX` | SDL | KMS/DRM card index 0..63; unset/automatic by default. Requires suitable backend/session. |
| `--scale nearest\|linear` | SDL | SDL scaling, default nearest; preserve 4:3. |
| `--vsync on\|off` | SDL | Default on; emulation retains 60000/1001 Hz cadence. |
| `--integer-scale` | SDL | Integer scale factors only; default off. |

See [display composition](DISPLAY-COMPOSITION.md) and
[production video](PRODUCTION-VIDEO.md). Windows Alt+Enter toggles fullscreen.

### Foreground filter

Windows and SDL soften the foreground by default. This includes the riders,
lettering and score displays. The LaserDisc picture in both openings and the
bezel keep their own filtering. The headless host also accepts these CLI
options after `ASSETS FIELDS [RF_REPLAY]`.

| Command line | Config key | Values and behavior |
| --- | --- | --- |
| `--foreground-filter on\|off` | `foreground-filter` | Default `on`. Use `off` to restore sharp edges without losing your spread settings. |
| `--foreground-sigma-x N` | `foreground-sigma-x` | Horizontal Gaussian spread from `0` to `0.8`. Default `0.32`. |
| `--foreground-sigma-y N` | `foreground-sigma-y` | Vertical Gaussian spread from `0` to `0.8`. Default `0.16`. |

Spread is measured in native foreground pixels. Larger values soften edges
more. Set one axis to zero to keep that direction sharp. Setting both to
zero disables the effect. For a slightly sharper picture, try
`--foreground-sigma-x 0.24 --foreground-sigma-y 0.12` or put these lines in
`starrider.conf`.

```ini
foreground-filter = on
foreground-sigma-x = 0.24
foreground-sigma-y = 0.12
```

## Audio

| Option | Host | Meaning / default |
| --- | --- | --- |
| `--no-audio` | Both | Decode/mix without opening host PCM output; default off. Does not disable the emulated sound board. |
| `--audio-driver NAME` | SDL | Default auto; examples alsa, pulseaudio, pipewire. |
| `--audio-device NAME` | SDL | Exact device name from list-devices; default system choice. |
| `--audio-buffer-samples N` | SDL | Power of two 128..4096, default 512. |
| `--audio-queue-ms N` | SDL | 20..500 ms, default 64; must hold at least two device buffers at 48 kHz. |

Windows uses WASAPI shared quad output with Windows speaker conversion.

## Controllers, bindings and calibration

All options in this table are available on both hosts except grab-mouse.

| Option | Meaning / default |
| --- | --- |
| `--joystick ALIAS=SELECTOR` | Repeatable alias assignment. SDL built-in default=auto; Windows default=none (keyboard-only). Later definitions replace the same alias. |
| `--bind ACTION=SOURCE[&SOURCE...]` | Repeat for OR alternatives; & requires all sources, ! requires release, none clears an action. First assignment replaces built-in alternatives; CLI replaces config alternatives for that action only. |
| `--steering-axis ALIAS:N\|none` | Absolute steering; SDL default default:0, Windows none. none uses digital ramps. |
| `--steering-calibration MIN:CENTER:MAX` | Signed 16-bit endpoints with MIN < CENTER < MAX; default -32768:0:32767. |
| `--steering-invert` | Reverse absolute steering, not digital left/right; default off. |
| `--steering-deadzone N` | Finite fraction 0 <= N < 1, default 0. |
| `--throttle-axis ALIAS:N\|none` | Separate pedal; default none. Disables automatic combined drive. |
| `--throttle-calibration RELEASED:FULL` | Distinct signed 16-bit endpoints, reversible; default -32768:32767. |
| `--drive-axis auto\|ALIAS:N\|none` | Combined throttle/brake; SDL default auto pairs steering axes 0/1, 2/3 etc.; Windows default none. Explicit drive and separate throttle cannot coexist. |
| `--drive-calibration FORWARD:CENTER:BACK` | Signed 16-bit endpoints, center strictly between stops; either direction legal. Default -32768:0:32767. |
| `--brake-threshold N` | Finite backward-travel fraction 0 < N <= 1; default 0.35. Full brake reached at max(0.9,N), full throttle at 0.9. |
| `--axis-threshold N` | Digital axis-source fraction 0 < N <= 1; default 0.35. |
| `--mouse-threshold N` | Movement per sampled field; integer 1..10000, default 1. |
| `--grab-mouse` | SDL only: capture relative mouse/spinner; default off. |
| `--background-input` | Permit unfocused controls; default off. Does not create global SDL keyboard/mouse events. |

Aliases use letters, digits, underscore and hyphen. Selectors: `auto`, `none`,
`index:N`, `name:NAME[#N]`; SDL also supports `guid:GUID[#N]` and
`path:/dev/input/by-id/...`. Occurrences are zero-based. Windows indices are WinMM
IDs, not SDL enumeration. Use list-devices before configuring. Windows axes are
0=X, 1=Y, 2=Z, 3=R, 4=U, 5=V; hat 0 is POV. SDL axis/button/hat parser indices are
0..32767 but must match real capabilities. Calibration endpoints are -32768..32767.

Actions: left, right, up, down, turbo, start1, start2, coin, test, advance, reset,
quit, bezel. SDL additionally supports volume-up and volume-down (unbound by
default). Sources: `key:NAME`, `button:ALIAS:N`, `axis:ALIAS:N:neg|pos`,
`hat:ALIAS:N:up|down|left|right`, `mouse:N`, `mouse-x:neg|pos`, `mouse-y:neg|pos`,
`none`. Windows keys include letters/digits, arrows, modifiers, F1..F24, named
keys or decimal `vkNN`; SDL uses scancode names. Do not put spaces around inner
`=` or `&`; spaces belonging to device/key names are literal. Chords do not
consume component inputs. Default keys: arrows drive, Z turbo, 1/2 start, 3 coin,
Q test, W advance, E reset, Escape quit, F1 bezel. Digital controls override
absolute axes while held. See [cabinet controls](CABINET-CONTROLS.md) and host
guides for complete source limits and binding examples.

## Scheduling (SDL only)

| Option | Meaning / default |
| --- | --- |
| `--prepare-ahead` | Preparation worker with one additional field of lookahead; default off. |
| `--worker-affinity[=on\|off]` | Separate board CPU when at least four CPUs are allowed; default on. |

## Inspection (both)

| Option | Meaning / default |
| --- | --- |
| `--list-drivers` | Print compiled SDL backends or Windows host adapters and exit; default off. |
| `--list-devices` | Print SDL displays/audio/controllers or Windows WinMM controllers and exit; default off. |
| `--test-inputs` | Check how your controls are mapped without loading ROMs or video files. Off by default. |

Run `starrider --test-inputs` from a terminal. With the inspection window in
focus, move the steering control, apply the throttle or brake, and press buttons
one at a time. The terminal shows the initial readings and prints a new line
only when a reported value changes. Press the quit key (Escape by default)
to end the test.

For example, hold down Turbo (Z by default) with the other buttons released.
Windows shows `turbo=1`. SDL/Linux shows `buttons=1000`, where the four digits
represent Turbo, Coin, Start 1 and Start 2 in that order. Releasing Turbo
changes the first digit back to `0`.

By default, the test runs until you quit. To stop automatically after 300 input
samples, run `starrider --test-inputs --frames 300`. Each check of the controls
counts as one sample, even if nothing changes and no new line appears.

On SDL/Linux, you can also check a joystick over SSH without opening a window.
This mode receives no keyboard or mouse events. Use Ctrl+C to stop it.

```sh
starrider --test-inputs --video-driver none
```

## Windows Debug renderer check

Use `--presentation-check` to validate Direct3D pixel readback with synthetic inputs.
