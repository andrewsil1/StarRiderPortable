# Sound-board implementation and hardware limits

The shared sound-board implementation uses the MAME-derived MC6809E backend and host audio adapters. Analog calibration remains unresolved.

## Primary evidence

- Williams Star Rider drawing set: https://arcarc.xmission.com/PDF_Arcade_Manuals_and_Schematics/Starrider%20Schematics.pdf
  PDF pages 25-27 are Sound Board Schematic sheets 1-3, drawing 16-8890. Sheet 2 shows timer/FIFO/DAC connectivity; sheet 3 shows four separately latched six-bit analog attenuation networks and the output amplifiers.
- Williams supplement: https://arcarc.xmission.com/PDF_Arcade_Williams/StarRiderSupplement.pdf
  PDF page 8, printed page 8, Sound System block diagram shows two FIFOs/DACs, four attenuators, four amplifier outputs, and stereo disc audio injected into alternating output buses. PDF page 20, printed page 16, documents upper/lower left/right speakers and paired volume controls.
- MAME Star Rider driver: https://github.com/mamedev/mame/blob/master/src/mame/williams/starrider.cpp
  Sections D-9941 Sound, machine configuration, sound_memory, sound FIFO/mix handlers and ROM definitions. Retrieved source still marks the game MACHINE_NO_SOUND | MACHINE_NOT_WORKING; its analog mix handlers only mask the six-bit data and do not produce a completed sound path. There are TODOs for FIFO-related clock stretching. Thus this is architectural evidence, not a ready-to-transplant working emulator.
- Contemporary Williams implementation: https://github.com/mamedev/mame/blob/master/src/mame/williams/williams.cpp
  Common older Williams configuration uses an M6808 CPU, PIA and MC1408 DAC. It illustrates command/PIA/DAC patterns but is not Star Rider's board: its CPU and sample timing architecture differ.

## Confirmed target

Star Rider uses the D-9941 sound board, with its own MC68B09E at 2 MHz (8 MHz / 4), a 6840 programmable timer and two 6821 PIAs. Two populated 2812 FIFOs feed two MC1408 8-bit DACs. A third FIFO/DAC path and TMS5220 speech provision are unpopulated. Do not assume a YM2151/CVSD/DCS or Defender-style sound board because the manufacturer matches.

Your R27U11.ROM is 8,192 bytes and SHA-1 e6f7984e014a5ace50b0b1428a386ae645b972f5, exactly matching the MAME Star Rider sound ROM definition. It belongs at E000-FFFF in a separate sound-CPU address space. It is not an extension of the main CPU's ROM bank.

MAME's map, to be cross-checked against the drawing decode logic during implementation:

| Sound CPU address | Device/action |
|---|---|
| C000-C007, mirrored through C07F | 6840 PTM |
| C080-C083, mirrored through C0FF | Host/speech PIA |
| C200 / C280, each mirrored for 128 bytes | FIFO 1 / FIFO 2 pop strobes |
| C380 / C400 | DAC 1 front / rear gain latches, six bits |
| C480 / C500 | DAC 2 front / rear gain latches, six bits |
| C580-C583, mirrored through C5FF | FIFO-status PIA |
| C700 / C780, each mirrored for 128 bytes | FIFO 2 / FIFO 1 load strobes |
| D000-D7FF | Populated 2 KiB sound RAM |
| E000-FFFF | Sound program ROM |

ROM sockets at 0000-BFFF are unpopulated in the documented set. Some strobe addresses have read side effects as well as write side effects. Preserve these and FIFO status/interrupt edge behavior; replacing them with ordinary byte arrays will not execute the ROM correctly.

The main CPU's PIA1 port B connects to the sound PIA's port A. The main CB2 strobe drives sound CA1; sound CA2 feeds main CB1 for acknowledgement. The sound PIA's CA1 interrupt reaches sound FIRQ; PTM/other sound IRQ sources are combined onto sound IRQ. These need real PIA direction/control registers and edge-sensitive interrupt behavior.


## Mixing architecture

The hardware produces four outputs, rather than just mixing everything to mono:

    front-left  = disc-left  + DAC1*front1 + DAC2*front2
    front-right = disc-right + DAC1*front1 + DAC2*front2
    rear-left   = disc-left  + DAC1*rear1  + DAC2*rear2
    rear-right  = disc-right + DAC1*rear1  + DAC2*rear2

The port includes this routing matrix and tests it with independent signals. Section 3 now supplies floating-point gains from an ideal-switch small-signal model of sheet 3: fixed 39k bias resistors and active-low paired branches of 20k, 10k, 4.7k, 2.2k, 1k and 470 ohms. The model includes the 4.7k input resistor and assumes a 4.7k AC load, normalized to code 63. This is an approximation to the analog network, not a calibrated transfer function. Relative DAC/disc level (currently a .18 effects scale), 10 Hz DC-blocking approximation, actual transistor behavior and cabinet controls remain unverified against hardware.

Windows sends separate front/rear effects and duplicated disc stereo as quad PCM through WASAPI; Windows maps that stream to the configured endpoint layout. Linux and decode-only diagnostics use stereo mixing. See the README for current output behavior; physical speaker placement and analog levels still require verification.

## Synchronization constraints

- Separate the disc transport timeline from generated audio. A disc seek invalidates buffered disc PCM, but should not arbitrarily reset the sound CPU, timer or FIFO state.
- Timestamp main-to-sound writes in emulated time. Run the sound CPU, PTM and FIFO transitions against a shared rational scheduler, and integrate DAC output between transitions into 48 kHz host samples. Never generate a sound event merely because a display frame was painted.
- Disc PCM follows the exact requested presentation frame/range, accounting for AAC priming and the source timestamp origin. H.264 keyframes affect decode cost, not the game's logical frame number.
- Do not accelerate generated sound merely because the disc is being scanned at 2x/3x/4x. Any change in synthesized engine pitch should result from sound-ROM execution and command input.
- Production uses a 24 MHz physical-time scheduler with independent main/sound CPUs. Disc-sync holds affect main CPU opportunities while sound and raster time continue. This replaces the upstream instruction-driven timing; exact board phase and analog equivalence remain unproven.
- PR8210 hold/reverse/fast-scan muting and pitch behavior need primary documentation or a hardware recording. The preview mutes held/reverse disc audio and uses forward varispeed interpolation as a declared policy, not a hardware finding.

## Current implementation and remaining acceptance

Both processors use independent instances of the same pinned MAME-derived
MC6809E backend, with vendored PIA/FIFO devices and per-E-cycle sound-board
advancement. FIFO stretching suspends CPU opportunities while timer/audio time
continues; reset cancels pending FIFO loads.

Main PB connects to sound PA, consistent with the sound ROM receive handler at
E359 and its C080 packet reads. Main/sound handshakes, FIFO behavior and ROM
execution have software checks in the repository test suite.

Hardware comparison is still needed for attenuator transfer functions, DAC/disc
levels, filtering and cabinet controls. Measure physical A/V drift and latency
separately from software sample/command correctness. Hold/reverse muting and
forward varispeed remain declared disc-audio policies, not verified PR8210 behavior.
