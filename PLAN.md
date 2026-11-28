# R3000A implementation plan

## Goal

Turn the extracted IOP lifter into a reusable PS1 R3000A LLVM IR backend.
Keep guest-visible CPU semantics explicit in the CPU state and generated IR;
runtime code should provide bus/device access and scheduling boundaries.

## Checkpoint 1: reference CPU contract

- Add PS1-named CPU and exception state, including pending load result,
  current branch-delay identity, COP0 state and bus callbacks.
- Implement a small reference interpreter for the base integer instruction
  set, aligned byte/halfword/word memory operations, basic COP0 transfers,
  branch-delay execution and exception entry.
- Fail closed on valid instructions not implemented yet. Never silently treat
  them as reserved instructions.
- Keep the existing extracted IOP lifter separate until it can consume the
  PS1 ABI and match this reference model.

Acceptance: project builds; CPU behavior can be compared instruction by
instruction against hardware test ELFs and a small independently assembled
MIPS-I corpus. Tests are a follow-up to this first implementation patch.

## Checkpoint 2: close core semantic gaps

- Implement LWL/LWR/SWL/SWR with load-delay forwarding and explicit byte-enable
  masks for partial-word stores; continue with coprocessor load delays,
  interrupt entry and delay-slot corner cases.
- Add PS1 segment translation, 2 MiB RAM mirrored through 8 MiB, scratchpad,
  BIOS and device regions, plus cached KUSEG/KSEG0 instruction fetches,
  uncached KSEG1 fetches and an explicit I-cache flush operation.
- Extend COP0/COP2 load delays, cycle-level interrupt latency, PS1 edge-triggered
  I_STAT/I_MASK behavior, and cache-control registers after the basic bus path
  is in place.
- Basic interrupt delivery is now exposed as six hardware pending lines,
  masked by COP0 Status and Cause state at CPU instruction boundaries.
- Preserve precise resume state for interpreted/faulting operations.

## Checkpoint 3: PS-X EXE and conservative discovery

- Parse the 2 KiB PS-X EXE header and load image, GP, entry PC, BSS and stack.
- Discover code from known roots and reachable control flow; retain explicit
  unknown/data classifications for ambiguous ranges and indirect transfers.
- Track overlays and guest writes to code ranges. Do not treat every aligned
  image word as executable.

## Checkpoint 4: PS1 LLVM IR backend

- Replace the IOP execution ABI with a PS1-specific context.
- Lower the supported subset to LLVM IR and preserve delayed-load, branch,
  exception and memory ordering across generated block exits.
- Compare each emitted instruction sequence with the reference interpreter;
  verify generated LLVM modules before native compilation.

## Checkpoint 5: GTE and system integration

- Add COP2/GTE state, commands, transfer delays and measured timing behavior.
- Add bounded scheduling points for MMIO, DMA, timers, interrupts and CD-ROM
  events.
- Boot synthetic PS-X EXEs and homebrew before attempting full games.

## Current checkpoint

Checkpoint 1's initial CPU state and integer execution slice is in place.
Checkpoint 2 is underway: the reference core now has unaligned merge
loads/stores and a PS1 memory map with cached instruction fetch. The I-cache
has explicit flush semantics; basic COP0 interrupt-line sampling is in place,
while interrupt-controller edges, cycle latency, and cache-control register
behavior remain open. Unsupported operations still return without advancing PC
so remaining gaps stay visible.

## Reference sources

- [PSX-SPX CPU specification](https://psx-spx.consoledev.net/dev/ps1/cpu/cpuspecifications/):
  R3000A load-delay, unaligned merge, exception and coprocessor behavior.
- [DuckStation LoongArch64 recompiler](https://github.com/stenzek/duckstation/blob/master/src/core/cpu_recompiler_loongarch64.cpp):
  merge masks and forwarding from a pending load for LWL/LWR.
- [PCSX-Redux change history](https://github.com/pcsx-redux/pcsx-redux/commits/main/):
  recent LWL/LWR load-delay behavior correction.
- [PSX-SPX memory map](https://psx-spx.consoledev.net/memorymap/) and
  [interrupt specification](https://psx-spx.consoledev.net/ps1/system/interrupts/):
  segments, mirrors, scratchpad access, and the CPU interrupt input.
