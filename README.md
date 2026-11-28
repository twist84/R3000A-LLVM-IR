# R3000A LLVM IR

An experimental static recompilation project for PlayStation software built
around the PlayStation's R3000A-derived CPU and LLVM IR.

This repository is being bootstrapped from the R3000A/IOP work in
[MIPS-To-LLVM-IR-To-C](https://github.com/twist84/MIPS-To-LLVM-IR-To-C).
The extracted lifter is an IOP-semantics reference only: it has no PS1 load
delay and its memory helpers do not implement the PS1 bus or I-cache.

## Current work

The PS1-specific CPU state and reference interpreter implement a MIPS-I subset
with delayed GPR writes, branch delay slots, LWL/LWR/SWL/SWR merge operations,
basic COP0 transfers, exceptions, explicit bus callbacks, and masked interrupt
line sampling. The memory-map adapter handles PS1 segment aliases, RAM mirrors,
scratchpad, BIOS, device callbacks, and basic instruction-cache behavior.
Unsupported valid instructions stop without advancing PC. See [PLAN.md](PLAN.md).

A separate PS1 LLVM IR generator now emits callable IR against this CPU state
and its bus, interrupt, and exception helpers. It lowers integer ALU operations,
branches, loads/stores (including merge operations), delayed-load behavior, and
branch-delay state. Unsupported instructions return an interpreter-fallback
status without changing the current PC. The extracted IOP emitter remains
separate.

Build `r3000a-ps1-lift` and run:

```text
r3000a-ps1-lift INPUT.bin BASE OUTPUT.ll SYMBOL
```

The input is a word-aligned linked code image; BASE is decimal or 0x-prefixed
hexadecimal. The generated function has signature `i32 (ptr cpu, i32 budget)`.
It returns 0 when the instruction budget is exhausted, 1 after exception entry,
2 at an unsupported instruction, 3 when the CPU/runtime context is unavailable,
or 4 when execution leaves the translated image. Generated modules share the `s_cpu_state`
layout and must be regenerated when that ABI changes. Use `llvm-as` from your
LLVM installation to assemble and validate the output before native compilation.

## Scope

The project will separate CPU recompilation from a full console runtime:

1. Define and validate PS1 CPU, memory, exception and coprocessor behavior.
2. Parse PS-X EXE files and conservatively discover reachable code.
3. Emit LLVM IR with precise fallback at unsupported instructions and
   hardware boundaries.
4. Add PS1-specific COP0 and GTE support after the integer path has
   differential coverage.
5. Handle overlays, code writes and PS1 instruction-cache behavior.

This is not yet a PlayStation emulator or a claim of compatibility with
commercial games. No BIOS or game data is included.

## Design constraints

- Guest behavior belongs in CPU state and generated IR, not game-specific
  runtime patches.
- Unsupported or ambiguous operations must stop with a precise resume state.
- Static discovery must not classify every aligned word as code.
- The build must not require proprietary BIOS or game files.
- PS2 IOP behavior is reference material only; PS1 behavior must be
  independently specified and validated.

## License

The source repository has no root license file. Licensing for this project
remains to be decided.
