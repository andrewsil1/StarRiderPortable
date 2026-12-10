# Third-party notices

## MAME

The MAME sources under `third_party/mame6809/` and
`third_party/mame_devices/` are pinned to revision
`7cf19f1da70c3cd3fc361e03a3c68246295995af`. Their source manifests record
upstream paths and SHA-256 hashes. Each directory includes the BSD-3-Clause
license; source files retain individual authorship notices.

The standalone CPU generator adapts MAME's MC6809E implementation and state
generator, credited to Nathan Woods and Olivier Galibert. Generated files retain
the corresponding notices.

`src/shared/williams_dma.inc` adapts the Williams blitter implementation by
Aaron Giles from MAME's `src/mame/williams/williamsblitter.cpp` at revision
`96df6a708bdd2bcfa8a8a75a2330e0a6b806ac86`, under
[BSD-3-Clause](third_party/mame6809/BSD-3-Clause).
`src/shared/ptm6840.hpp` incorporates timer behavior informed by James Wallace's
MAME `src/devices/machine/6840ptm.cpp`, under the same license.

Copyright notices for the MAME portions:

- MC6809 core: Nathan Woods. The original implementation also states
  `Copyright John Butler`.
- MC6809 generator: Olivier Galibert.
- 6821 PIA: Aaron Giles and Nathan Woods.
- 2812 FIFO: Vas Crabb.
- Williams blitter adaptation: Aaron Giles.
- 6840 timer adaptation: James Wallace.

```text
Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are
met:

1. Redistributions of source code must retain the above copyright
   notice, this list of conditions and the following disclaimer.

2. Redistributions in binary form must reproduce the above copyright
   notice, this list of conditions and the following disclaimer in the
   documentation and/or other materials provided with the distribution.

3. Neither the name of the copyright holder nor the names of its
   contributors may be used to endorse or promote products derived from
   this software without specific prior written permission.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS
IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED
TO, THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A
PARTICULAR PURPOSE ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT
HOLDER OR CONTRIBUTORS BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL,
SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED
TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR
PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS
SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```

## FFmpeg

Star Rider uses shared libraries from [FFmpeg](https://ffmpeg.org/), supplied
separately by the user. `starrider --help` reports the licenses of the loaded
FFmpeg libraries. The runtime provider supplies the corresponding licenses
and source. See the [runtime installation guide](docs/BINARY-DISTRIBUTION.md).

## SDL2

The Linux host uses [SDL2](https://wiki.libsdl.org/SDL2/Introduction) from the OS,
copyright Sam Lantinga and contributors, distributed under the zlib license.
See the [SDL2 license](https://github.com/libsdl-org/SDL/blob/SDL2/LICENSE.txt).

## Procedural bezel

The included procedural bezel has its own [provenance record](artwork/PROVENANCE.md).
The project distributes its original bezel under [GPL version 3](COPYING).
