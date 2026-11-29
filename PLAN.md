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

- [x] Keep the IOP execution ABI separate and add a PS1-specific generated
  function using the PS1 CPU state and bus helpers.
- [x] Lower a defined MIPS-I integer, control-flow, and memory subset to LLVM
  IR, preserving delayed loads, branch delay slots, interrupts, exceptions,
  and bus callback ordering across budget and fallback exits.
- [ ] Differentially compare emitted instruction sequences with the reference
  interpreter and assemble generated modules in automated coverage.
- [ ] Extend lowering to COP0, division, COP2/GTE and system scheduling points.

## Checkpoint 5: GTE and system integration

- Add COP2/GTE state, commands, transfer delays and measured timing behavior.
- Add bounded scheduling points for MMIO, DMA, timers, interrupts and CD-ROM
  events.
- Boot synthetic PS-X EXEs and homebrew before attempting full games.

## Current checkpoint

Checkpoint 4 now has a separate PS1 LLVM IR generator and the
`r3000a-ps1-lift` command-line tool. The emitted subset includes scalar
integer operations, control flow, loads/stores, load-delay merge behavior,
interrupt checks, and exception/bus slow paths. Unsupported instructions return
to a precise PC for an interpreter handoff. The reference CPU includes the PS1
memory map and basic COP0 interrupt-line sampling. Differential validation and
LLVM assembly checks remain, followed by COP0/COP2/GTE and system timing work.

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
