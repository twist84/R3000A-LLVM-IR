# R3000A LLVM IR

An experimental static recompilation project for PlayStation software built
around the PlayStation's R3000A-derived CPU and LLVM IR.

This repository is being bootstrapped from the R3000A/IOP work in
[MIPS-To-LLVM-IR-To-C](https://github.com/twist84/MIPS-To-LLVM-IR-To-C).
The first extraction reuses its conservative LLVM IR emitter as a starting
point. That emitter models the PS2 IOP's execution contract and explicitly
does **not** model R3000A load delay slots. It is therefore a source baseline,
not yet a PlayStation-correct recompiler.

## Scope

The project will separate CPU recompilation from the PS2 runtime and grow
toward static recompilation of PlayStation executables:

1. Extract the reusable MIPS-I decoder/lowering from the IOP recompiler.
2. Define a PlayStation CPU state and execution ABI, including load-delay,
   branch-delay, exception, and memory behavior.
3. Parse PS-X EXE files and conservatively discover reachable code.
4. Emit and compile LLVM IR for supported instructions, with precise fallback
   at unsupported instructions and hardware boundaries.
5. Add PlayStation-specific COP0 and GTE support after the integer CPU path
   has differential coverage.

The first milestone is CPU translation of a small synthetic MIPS-I program.
It does not include a BIOS, game assets, a complete PlayStation emulator, or a
claim of compatibility with commercial games.

## Design constraints

- Guest behavior and exception semantics belong in the generated IR and the
  CPU contract, not in game-specific runtime patches.
- Unsupported or ambiguous instructions must exit with enough state for a
  correct interpreter fallback.
- Static discovery must not classify every aligned word as code.
- The build must not require proprietary BIOS or game files.
- PS2 IOP behavior is reference material only; PlayStation-specific behavior
  must be independently specified and validated.

## Status

The repository is empty at project start. The initial extraction will add the
portable lifter core and a small command-line front end. The first follow-up
checkpoint is to replace the IOP execution ABI assumptions with the explicit
PlayStation R3000A contract before relying on emitted code for PS1 programs.

## License

The source extraction follows the license of the upstream repository. See
[LICENSE](LICENSE) once the upstream license has been carried over.
