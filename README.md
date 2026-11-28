# R3000A LLVM IR

An experimental static recompilation project for PlayStation software built
around the PlayStation's R3000A-derived CPU and LLVM IR.

This repository is being bootstrapped from the R3000A/IOP work in
[MIPS-To-LLVM-IR-To-C](https://github.com/twist84/MIPS-To-LLVM-IR-To-C).
The extracted lifter is an IOP-semantics reference only: it has no PS1 load
delay and its memory helpers do not implement the PS1 bus or I-cache.

## Current work

Checkpoint 1 and the first part of checkpoint 2 add a PS1-specific CPU state
and reference interpreter for a small MIPS-I integer subset, including delayed
GPR writes, branch delay slots, LWL/LWR/SWL/SWR merge operations, basic COP0 transfers, exceptions, and
explicit memory callbacks with byte-enable masks for writes, and masked
interrupt-line sampling. The memory-map
adapter handles PS1 segment aliases, RAM mirrors, scratchpad, BIOS, external
device callbacks and basic instruction-cache behavior. Unsupported
valid instructions stop without advancing PC. See [PLAN.md](PLAN.md).

KUSEG and KSEG0 instruction fetches use a direct-mapped 4 KiB I-cache;
KSEG1 fetches bypass it. Writes leave cached code stale until the explicit
I-cache flush API is called. Hardware interrupt lines feed Cause.IP and enter
through COP0 when enabled by Status. Interrupt-controller edges and cycle
latency are supplied by the system layer; this bus does not model timing yet.

The extracted IR emitter remains separate until it is migrated to this CPU
contract and compared instruction-by-instruction against the interpreter.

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
