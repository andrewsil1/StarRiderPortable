# Linux output volume

The SDL frontend provides `volume-up` and `volume-down` input actions. They
adjust the combined disc and sound-board output in 5% steps, from 0% (mute)
to 100% (unity gain). Holding repeats after 400 ms, then every 150 ms;
holding both cancels adjustment. Normal focus/background-input rules apply.
Changes affect subsequently queued PCM; existing queued audio drains normally.
The current percentage is printed to the console when it changes.

Volume starts at 100% each launch and is not saved. This is application gain;
the Linux system mixer remains independent. No generic controller buttons
are assigned. For example, add these to a Linux config for keyboard control:

```ini
bind = volume-up=key:PageUp
bind = volume-down=key:PageDown
```

The supplied Batocera profile maps shifted P1 Green to volume up and shifted
P1 Blue to volume down (primary I-PAC raw buttons 8 and 9). No additional
software shift button is required. Adapt these bindings to your controller.
