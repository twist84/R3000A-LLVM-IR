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

- Implement and test LWL/LWR/SWL/SWR, coprocessor load delays, interrupt entry
  and delay-slot corner cases.
- Add PS1 memory map, RAM/BIOS mirrors, scratchpad and instruction-cache
  behavior (including explicit cache flush semantics).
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

Checkpoint 1 is in progress. This patch adds the first CPU state and integer
execution slice. Unsupported operations return without advancing PC so the
next patch can add them without hiding gaps.
