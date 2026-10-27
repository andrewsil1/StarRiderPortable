# Cabinet encoder mapping

The SDL and Windows host adapters map an absolute axis to a cabinet position before calling
the shared core. A held axis therefore remains at one position; it does not
simulate a held arrow key or depend on the number of fields sampled.

## Cabinet signals

Steering uses six reflected-binary (Gray-code) opto channels. The low six
bits of the steering port encode 64 positions; the host maps the center to 32.
Throttle uses four channels and 16 positions. Two independent active-low brake
switches expose four combinations. Start buttons and Turbo have separate signals.

The host emits cabinet signals; game rules execute from user-supplied ROMs.

## Host calibration and remaining uncertainty

SDL exposes signed axes in -32768..32767; an axis number has no guaranteed
physical meaning ([SDL documentation](https://wiki.libsdl.org/SDL2/SDL_JoystickGetAxis)).
Use `--list-devices` to choose a device explicitly, then `--test-inputs` to see
raw axes, quantized positions and Gray bits without loading ROMs/media.

The SDL default joystick mapping uses the steering stick's paired vertical axis:
push forward for 0..15 throttle, center to release throttle/brake, and pull back
through all four brake switch combinations. `--drive-axis auto` follows the steering
alias and pairs raw axis indices 0/1, 2/3, etc. SDL does not guarantee this axis
layout, so `--drive-axis ALIAS:N` explicitly selects another vertical axis.
`--drive-calibration FORWARD:CENTER:BACK` measures each half separately (default
`-32768:0:32767`); reverse its endpoints to reverse direction. The first brake
stage engages at
`--brake-threshold 0.35`, a configurable fraction of backward travel; the second
engages halfway between that threshold and 90%, and full brake engages at 90%.
Thresholds above 90% compress these stages into the remaining travel (at 100%
the mapping jumps directly to full brake). Full throttle is reached by 90% of
forward travel, allowing some shortfall at the nominal stop. These are host
thresholds, not measured cabinet opto angles. Forward travel never brakes,
and backward travel always releases the axis's throttle. Steering remains independent.

```sh
starrider --test-inputs --joystick stick=path:/dev/input/by-id/DEVICE-event-joystick \
  --steering-axis stick:0
```

A separate absolute throttle/pedal remains available; selecting `--throttle-axis`
disables automatic combined mode. `--drive-axis none` explicitly disables combined
mode without selecting a pedal. An explicit combined axis and separate throttle
axis cannot be selected together.

```sh
starrider --test-inputs --joystick wheel=path:/dev/input/by-id/DEVICE-event-joystick \
  --steering-axis wheel:0 --steering-calibration -32768:0:32767 \
  --throttle-axis wheel:1 --throttle-calibration 32767:-32768
```

Measure left stop, released center and right stop for steering, and released
and full travel for throttle. Use those measured values in the calibration
arguments. `--steering-invert` reverses direction while retaining center 32;
reversed throttle endpoints handle pedals/triggers with opposite polarity.
Test direction, released/full throttle and all independent buttons in the
original ROM's control test before evaluating road feel.

The default steering curve maps each side of center linearly to 0..32/32..63,
rounding to the nearest encoder position. A separate throttle maps linearly to
0..15; combined-stick throttle scales
the first 90% of forward travel to that range and clamps beyond it.
The default host deadzone is zero; `--steering-deadzone` is an explicit optional
device-jitter adjustment, not a claimed cabinet deadzone.

The scanned schematics show channel wiring and the mechanical assembly, but do
not establish the code plate's angular boundaries, total travel, spring torque,
hysteresis or precise mechanical neutral zone. Uniform host-axis spacing is an
approximation. Matching electrical states and ROM decoding does **not** establish
an exact angle-to-state curve or identical cabinet feel. That requires measured
original hardware or a dimensioned code-plate drawing; no such measurements
have been claimed here. The original ROM still applies its own interpretation
of these states.

In the SDL host, steering defaults to axis 0 of SDL's first joystick and combined throttle/brake
to its paired axis 1. Select aliases explicitly on multi-device cabinets such as
the Picade. Keyboard arrows retain
the existing ramps and override the corresponding absolute axis while held.
Explicit `--bind ...=axis:...:neg|pos` bindings remain digital threshold bindings.
Focus loss or disconnection neutralizes an active absolute steering device to
32, releases throttle to 0, and releases the combined-axis brake. No extra smoothing or synthetic intermediate
opto transitions are inserted when an axis jumps between sampled positions.

The Windows host retains keyboard-only defaults. It offers the same configurable
logical actions and calibration through native Win32/WinMM input. See
[Windows controls](WINDOWS-HOST.md) for its device selectors and capabilities.
