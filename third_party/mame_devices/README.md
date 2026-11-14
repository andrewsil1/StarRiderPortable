# Pinned MAME PIA and FIFO sources

The 6821 and 2812 `.cpp`/`.h` files originate from MAME revision
`7cf19f1da70c3cd3fc361e03a3c68246295995af`.
`sources.json` records original paths and upstream SHA-256 hashes, with a separate
`patched_sha256` for locally modified files. Their BSD-3-Clause
license text and original copyright notices are retained. The root build verifies
those hashes before compiling `starrider_devices`; no network fetch is required.

The only local change is a count accessor in `2812fifo.h` for the standalone
wrapper. Upstream latches data on a PL rising edge only when the input register
is free. A busy load preserves the queued byte and flags.
MR release with PL high also loads the current input word; it remains in the
input register until PL falls. The wrapper counts this accepted word.
This follows the AMD 1976 MOS/LSI Data Book, Am2812 application discussion,
printed page 7-32. The original copyright and license remain intact.

`host/emu.h` supplies lifecycle, callback binding, side-effect suppression and
registered storage for native, same-executable checkpoints.
`host/logmacro.h` suppresses MAME logging. They contain no device algorithms,
scheduler or full MAME framework. Checkpoints are not a portable file format.

`../../src/shared/pia_fifo.cpp` wraps the actual device objects. It exposes the existing
board callback style, separates driven masks from resolved levels, resolves port B
and CB2 using explicit board pulls, and provides non-acknowledging PIA peeks.
The default Star Rider pull resolution is high. FIFO occupancy is shadowed for
diagnostics; input-ready, output-ready, data, ripple and half-full transitions
come from the upstream device implementation. The board-safe FIFO load refuses a busy
input; raw PL/data/PD/MR/OE interfaces remain available for tests and future wiring.

FIFO reset preserves external pin levels, as the chip model does. The sound-board
adapter explicitly drives PD low when resetting its connected PTM. E-stretching
waits for input-register ready, not total occupancy or an output pop alone.

The PIA's E-restored strobe is immediate in this MAME implementation. FIFO
propagation delay and serial operation are upstream TODOs; the half-full threshold
is an approximation. Adoption does not resolve those limitations or independently
verify Star Rider board wiring.
Holding PL high prevents the input word from rippling even when a dump opens
space downstream. Releasing PL permits that word to move; no rejected command
is queued for later acceptance. Reset-release behavior is also described in the
manufacturer's datasheet user note 4, printed page 6-5 (IR polarity is inverted
on Am2812 relative to Am2813).

Datasheet user notes 3 and 5 on printed page 6-5 also define the implemented
parallel output behavior: with PD held high on an empty FIFO, the first arrival
reaches the outputs, asserts then clears OR, and is consumed. Further arrivals
wait behind that retained output until PD falls. The consumed-output state is
included in checkpoints and cleared by reset. OR callbacks preserve this order
but execute immediately; the specified minimum pulse duration is not modeled.
While OE is low, PD transitions do not consume words and Q is high impedance;
parallel loading remains enabled. The wrapper synchronizes its diagnostic count
from the device after pin operations, including consumption during a load.
OE changes partway through an asserted PD pulse remain a timing limitation;
the model does not synthesize a PD edge when OE changes.
PD falling only refills an empty output register. This also prevents an
inhibited rising edge followed by OE reenable from overwriting valid output.
The register-transfer rule on printed page 6-6 supports this empty-destination
guard. It does not establish the OE-edge policy: the PD-to-OR timings on printed
page 6-4 assume OE high and specify no OE/PD overlap relationship. Behavior when
OE changes during a dump, including refill timing after an accepted dump, is
provisional; the control block diagram is not an internal gate-level definition.
The AMD 1974 Data Book (printed page 5-45) and 1980 MOS/LSI Data Book (printed
page 6-3) repeat the inhibition note without specifying those overlap transitions.
