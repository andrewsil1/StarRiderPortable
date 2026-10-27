# Occlusion replay inputs

`occlusion-inputs.bin` is an 18,000-field ordinary-input recording. Each field is a little-endian
16-bit mask in `sr::Input` member order (bits 0..11). It includes boot, two coins,
start, throttle, turbo and steering. Checks replay the same inputs without independent controller feedback.

The production gameplay check uses it to reach nonzero disc-authored mask
geometry and the end/score mode, while checking sound cadence and emitting
cross-configuration RAM/image/audio checkpoints. It never patches emulated RAM
or writes NVRAM.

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
