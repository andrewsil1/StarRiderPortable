# Third-party notices

The MAME sources under `third_party/mame6809/` and
`third_party/mame_devices/` are pinned to revision
`96df6a708bdd2bcfa8a8a75a2330e0a6b806ac86`. Their source manifests record
upstream paths and SHA-256 hashes. Each directory includes the BSD-3-Clause
license; source files retain individual authorship notices.

The standalone CPU generator adapts MAME's MC6809E implementation and state
generator, credited to Nathan Woods and Olivier Galibert. Generated files retain
the corresponding notices.

`src/shared/williams_dma.inc` adapts the Williams blitter implementation by
Aaron Giles from MAME's `src/mame/williams/williamsblitter.cpp` at the same
revision, under [BSD-3-Clause](third_party/mame6809/BSD-3-Clause).
`src/shared/ptm6840.hpp` incorporates timer behavior informed by James Wallace's
MAME `src/devices/machine/6840ptm.cpp`, under the same license.

FFmpeg and SDL2 are external build/runtime dependencies. Redistribution of
their binaries must include the notices and other materials required by the
specific builds selected by the distributor.
