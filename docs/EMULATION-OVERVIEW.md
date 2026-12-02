# Emulation and implementation overview

For installation and play, start with [Getting started](../GETTING-STARTED.md).
Commands in this guide run from the repository root.

The emulator provides ROM-driven sound, Windows/Linux graphics frontends,
shared FFmpeg decoding and a physical-time board scheduler.

Original manuals and schematics are external reference material.

## Implementation

### Sound and media

- **ROM-driven sound effects:** an independent D-9941 sound-board model executes the original sound ROM with a 6809 CPU, PIAs, 6840 timers, two 2812 FIFOs and dual DACs. Effects mix with stereo disc audio at 48 kHz and run independently of disc transport.
- **Four-channel Windows sound:** shared-mode WASAPI receives 48 kHz, 16-bit front-left/front-right/back-left/back-right PCM. Front/rear effects remain separate; disc stereo feeds both pairs. Windows maps the quad stream to the default playback device's configured speaker layout and sample rate, including downmixing for stereo/headphones. Configure the actual speaker layout in Windows Sound settings; no game switch is needed. Linux output and decode-only diagnostics retain stereo mixing. Physical surround-speaker placement and analog cabinet levels still require listening verification.
- **Indexed H.264/AAC playback:** Shared FFmpeg libraries decode H.264 video and AAC audio on Windows and Linux. Seeks decode to the exact requested frame; the game controls disc position and speed.
- **Disc-authored occlusion:** enabled in production playback. The indexed MP4 carries pre-decoded Manchester data for timed receiver SRAM writes. Only the legacy player reads that data from a sidecar. The original ROM validates the packets and draws the scenery masks. Publication timing follows the schematic and capture-derived estimates; original-board timing equivalence remains unproven.
- **Continuous disc-audio mixing:** a source-sample cursor follows transport commands across fields and seeks. Forward speeds use varispeed interpolation; hold and reverse mute disc audio.
- **Separate NVRAM:** settings and scores save to `NVRAM-modern.bin`, leaving the original NVRAM file intact.

### Hardware emulation

Accuracy work targets major hardware simplifications by comparing the implementation with component specifications, MAME device behavior, the game ROMs and available board captures. Detailed review of the Williams schematics and bill of materials (BOM) guides device selection, signal routing, clock relationships and component values/tolerances, including the disc-sync circuitry. This grounds changes in the hardware design; unresolved wiring and electrical assumptions remain explicit approximations.

- **Shared MAME CPU implementation:** the main and D-9941 sound processors use independent instances of the same standalone MC6809E backend, with cycle-level bus accesses, interrupt sequencing and wait-state behavior. Sound FIFO clock stretching suspends its CPU while timer and audio time continue.
- **Physical-time scheduling:** a 24 MHz master timeline coordinates CPU execution, raster counters, FIELD transitions, DMA and sound, replacing instruction-budget timing. Fields run at 60000/1001 Hz (approximately 59.94 Hz), supporting normal disc motion at approximately 29.97 frames/sec.
- **Disc-sync clock inhibition:** a reconstructed circuit model can hold main CPU E-clock opportunities while raster and sound time continue. These holds affect how much CPU work fits between video events and when the ROM observes raster and interrupt state. Modeling them is therefore expected to improve gameplay timing and alignment of generated graphics with disc motion, rather than merely matching an average CPU speed. The raster counter and sync model incorporate available board-capture evidence; exact original-board timing remains unproven.
- **Timed VGG DMA:** blitter work has modeled duration and completion interrupts while CPU execution proceeds concurrently.
- **MAME PIA/FIFO devices:** 6821 and 2812 implementations provide detailed handshakes, interrupt acknowledgement, port direction, FIFO ripple and readiness. Sound-board clock stretching follows FIFO input readiness.
- **Timer and graphics semantics:** 6840 gates, prescaling and one-shot interrupt behavior; Williams blitter masks, transparency, shifting, remapping and row wrapping; independent graphics-ROM banking and page-1F framebuffer stencils.

### Runtime and performance

- **Configuration and controls:** commented Windows/SDL templates cover runtime options with command-line overrides. Keys, buttons, hats and chords can drive digital actions and axis ramps. The Batocera cabinet profile follows its native I-PAC shifted outputs for coin, exit and service controls.
- **Native C++20/CMake:** the CPU backend is generated from the vendored MAME sources.
- **Shared field pipeline and pacing:** Windows and SDL use copied field state to overlap board execution with output preparation, and a common rational presentation-release clock. Native device waits remain in their adapters. Optimized builds use link-time optimization by default; CMake and the Windows build script retain an explicit toolchain-troubleshooting opt-out.
- **Direct3D 11 presentation:** game graphics, decoded video and bezel are composed together and presented through DXGI with vsync. A graphics worker handles compositor waits through a bounded, timestamped image queue.
- **Display-resolution overlay coverage:** D3D11 and SDL OpenGL/GLES shaders map the native 320x256 VGG bitmap directly to the current 4:3 viewport, preserving consistent stroke weight with fractional coverage. Disc calibration retains its 640x480 coordinates. Optional `frontal/frontal-hd.bmp` bezel artwork is cached at the current viewport size and rescaled/uploaded only when that size or the artwork changes. See [composition and filtering](../docs/DISPLAY-COMPOSITION.md).
- **Video prefetch and caching:** a separate decoder worker prepares exact frame ordinals; cached frames and backgrounds avoid repeated work.
- **Efficient emulation:** event-bounded scheduling skips idle master ticks, periodic clock schedules reuse computed transitions, and sound processing batches work at observable boundaries.
- **Efficient image transformation:** row clipping, contiguous copies and expansion of visible pixels reduce background-processing work.
- **Completion-owned audio buffers:** output buffers are reused after device completion, and presentation delays preserve queued audio. Obsolete visual snapshots may be replaced without skipping emulated fields or generated audio.

## Limitations

This remains a development emulator. Disc-sync electrical parameters, laserdisc/PIF behavior and analog sound reproduction include approximations. Fine-grained bus arbitration, partial raster-visible blitter writes and some timer modes remain unmodeled. Exact original-board timing, full-game acceptance and physical audio/video alignment are not established; occasional presentation gaps remain.

## Development builds

Development diagnostics are compiled only in Debug. Use `./Build-StarRider.ps1 -Configuration Debug` for the full diagnostic suite and `./Start-StarRider.ps1 -Configuration Debug` to run that application. Release (also RelWithDebInfo and MinSizeRel) omits replay/check command modes, trace observers, profiling clocks, presentation records, and audio/video measurement counters. Release retains gameplay timing, buffering, clipping, error handling, NVRAM saving, and the F1 bezel toggle. The `-NoInhibition` launcher control selects the Debug executable.

See [startup and NVRAM](STARTUP-CACHE.md) for checkpoint behavior,
[directory layout](DIRECTORY-LAYOUT.md) for source and publishing scope.
