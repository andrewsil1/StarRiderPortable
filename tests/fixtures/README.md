# Test fixtures

## Synthetic indexed disc

`synthetic-disc.mp4.xz` expands to a playable indexed MP4 with the full
31,962-picture timeline. A bright column cycles through six positions.
Alternating raster lines have different chroma. The left and right channels
carry generated 750 Hz and 1,500 Hz tones. Each of the 63,924 timed metadata
samples contains its ordinal, picture and parity, with empty receiver writes.
The generator computes all three tracks from these rules without input media.

CTest expands the fixture automatically using Python's standard library.
To regenerate it, use Python 3 and an FFmpeg CLI with the libx264 and AAC
encoders. From the repository root, run
`python tests/fixtures/generate_synthetic_disc.py tests/fixtures/synthetic-disc.mp4.xz`.
The supplied fixture was authored with FFmpeg 8.1.2. Different encoder builds
can produce different bytes. Its expanded MP4 is 23,011,143 bytes with SHA-256
`d45eb04e645f4bc43dcd65f23510dfdff25780fabb82e7ea478eb0927f777275`.

## Occlusion replay inputs

`occlusion-inputs.bin` is an 18,000-field ordinary-input recording. Each field is a little-endian
16-bit mask in `sr::Input` member order (bits 0..11). It includes boot, two coins,
start, throttle, turbo and steering. Checks replay the same inputs without independent controller feedback.

The gameplay and startup-cache integration checks create private factory NVRAM
through the production ROM's blank-CMOS initialization and ordinary Advance
input, then restart from that file. They do not read or overwrite the player's
asset-directory NVRAM. The generated test settings are removed on exit.

The `gameplay_replay_contract` check continues an ordinary replay for 32 fields,
then repeats that window from a same-build board checkpoint and separately
restored NVRAM. Every field must reproduce the complete serialized board state,
persistent bytes, video request and generated PCM. Debug also repeats with a
passive timing observer and requires identical results. This verifies replay and
observation behavior without embedding ROM bytes, extracted tables or a preferred
race outcome. It does not measure host presentation or physical input latency.
