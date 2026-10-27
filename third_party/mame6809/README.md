# Standalone MAME MC6809E execution backend

Pinned source: MAME `96df6a708bdd2bcfa8a8a75a2330e0a6b806ac86`, retrieved
October 19, 2026. `sources.json` contains upstream paths and SHA-256 hashes.
The upstream files here are unmodified. The BSD-3-Clause text and upstream
copyright notices are retained. The instruction generator is by Olivier
Galibert; CPU implementation files identify Nathan Woods and historical credit.

`../../tools/generate_mame_cpu.py` verifies those hashes and generates the
standalone host into the CMake build directory. Python 3 is required at build
time. There is no network dependency during generation or normal builds.

The generated `sr::mame::Cpu` uses working copies of MAME's opcode lists with
additional cycle-yield annotations and the unchanged upstream state generator.
The original grouped version is also generated as `sr::mame_grouped::Cpu` for
differential checks. Vendored inputs remain unmodified. It retains register
layout, flags, addressing, interrupt/wait
control flow, dummy reads, bus operations and resumable state stack. Adaptations:

- Replace MAME device/debugger/address-space services with explicit callbacks.
- Use the MC6809E convention of one E cycle per input execution cycle.
- Classify opcode, argument, data and vector reads independently.
- Call the host's cycle callback at the start of each charged cycle, before its
  bus operation. The callback may update lines but must not reenter execution.
- Preserve upstream NMI edge qualification and IRQ/FIRQ levels.
- Default vector reads use the normal bus, charged one cycle each, as upstream
  does when no separate interrupt-vector callback is configured.
- Debugger wait/exception and interrupt-notification hooks are no-ops. Optional
  instruction and illegal-opcode notifications remain available.
- Omit MAME save-state/debugger/disassembler/configuration services. This adapter
  does not yet expose serialization, BA/BS pins, external HALT arbitration or
  complete board reset sequencing.
- Support little-endian hosts explicitly, with a compile-time check. Instances
  are noncopyable/nonmovable because upstream execution contains register pointers.

`run(budget)` returns the actual charged cycles. The normal adapter splits dummy
groups and annotates other bus endpoints so `resume(1)` never crosses an E-cycle
boundary on the tested paths. The grouped reference retains upstream budget
overshoot. Every charged cycle still calls the host.
`resume(budget)` executes only one resumable dispatch, allowing tests to observe
instruction boundaries without starting the next instruction. It may return zero
when completing computation after an earlier suspended bus access. `reset()`
schedules the upstream vector sequence rather than reading the vector eagerly.
The cycle count is cumulative across resets; reset preserves registers/input
levels as upstream does while resetting interrupt qualification and execution.

The cycle-yield transformation expands fixed dummy groups (using the non-native
6809 branch), annotates previously unmarked operand/memory endpoints, and adds a
zero-charge continuation after EXG/TFR local scopes. No bus address, value or
total cycle charge is intentionally changed. The generator rejects continuation
indexes too large for the upstream 9-bit state stack. Differential checks compare
complete bus traces, memory, register state and charge against the grouped source.

This library supplies independent CPU instances for normal main and sound board
execution, as well as isolated checks. The grouped reference backend is linked
only into CPU differential checks. Passing CPU/sound tests are not evidence of
correct Star Rider raster/DMA/PIF electrical timing.
