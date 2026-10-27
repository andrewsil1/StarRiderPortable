# Pinned MAME PIA and FIFO sources

The 6821 and 2812 `.cpp`/`.h` files are unmodified MAME sources from revision
`96df6a708bdd2bcfa8a8a75a2330e0a6b806ac86`, retrieved October 19, 2026.
`sources.json` records original paths and SHA-256 hashes. Their BSD-3-Clause
license text and original copyright notices are retained. The root build verifies
those hashes before compiling `starrider_devices`; no network fetch is required.

`host/emu.h` supplies only lifecycle, callback binding and side-effect suppression.
`host/logmacro.h` suppresses MAME logging. They contain no device algorithms and
do not implement save-state serialization, a scheduler or the full MAME framework.

`../../src/shared/pia_fifo.cpp` wraps the actual device objects. It exposes the existing
board callback style, separates driven masks from resolved levels, resolves port B
and CB2 using explicit board pulls, and provides non-acknowledging PIA peeks.
The default Star Rider pull resolution is high. FIFO occupancy is shadowed for
diagnostics; input-ready, output-ready, data, ripple and half-full transitions
come from the upstream implementation. The board-safe FIFO load refuses a busy
input; raw PL/data/PD/MR/OE interfaces remain available for tests and future wiring.

FIFO reset preserves external pin levels, as the chip model does. The sound-board
adapter explicitly drives PD low when resetting its connected PTM. E-stretching
waits for input-register ready, not total occupancy or an output pop alone.

The PIA's E-restored strobe is immediate in this MAME implementation. FIFO
propagation delay and serial operation are upstream TODOs; the half-full threshold
is an approximation. Adoption does not resolve those limitations or independently
verify Star Rider board wiring.
