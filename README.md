[Windows Snapshot](https://sourceforge.net/projects/cc65/files/cc65-snapshot-win32.zip)

[Documentation](https://cc65.github.io/doc)

[Wiki](https://github.com/cc65/wiki/wiki)

[![Build Status](https://api.travis-ci.org/cc65/cc65.svg?branch=master)](https://travis-ci.org/cc65/cc65/builds)

cc65 is a complete cross development package for 65(C)02 systems, including
a powerful macro assembler, a C compiler, linker, librarian and several
other tools.

cc65 has C and runtime library support for many of the old 6502 machines,
including

- the following Commodore machines:
  - VIC20
  - C16/C116 and Plus/4
  - C64
  - C128
  - CBM 510 (aka P500)
  - the 600/700 family
  - newer PET machines (not 2001).
- the Apple ]\[+ and successors.
- the Atari 8-bit machines.
- the Atari 2600 console.
- the Atari 5200 console.
- GEOS for the C64, C128 and Apple //e.
- the Bit Corporation Gamate console.
- the NEC PC-Engine (aka TurboGrafx-16) console.
- the Nintendo Entertainment System (NES) console.
- the Watara Supervision console.
- the VTech Creativision console.
- the Oric Atmos.
- the Oric Telestrat.
- the Lynx console.
- the Ohio Scientific Challenger 1P.

The libraries are fairly portable, so creating a version for other 6502s
shouldn't be too much work.

# 65816 targets (this fork)

This tree is a fork of cc65 that adds two 65816 native-mode targets,
`apple2gs` and `ucgs`, built for the uC-GS project. The uC-GS repository
(Merlin32 firmware sources plus the pinned GSSquared emulator harness,
see its `docs/cc65-iigs.md` and `docs/cc65-65816-remediation.md`) is the
machine oracle for everything here.

## Targets

- `apple2gs` — 65816 native mode (`g_preamble` emits `.setcpu "65816"`,
  `.A16`, `.I16`), M and X 16-bit, `int` 16 bits, near pointers 16 bits.
  Code, data and stack live in bank `$00`, DP `0`, DBR `0`, hardware
  stack `$1000-$1FFF` with `S = $1FFF`. `libsrc/apple2gs/crt0.s` owns
  startup (it enters native mode itself with `sei; clc; xce`, so a
  hand-off from emulation state works too), then sets `S = $1FFF`, clears
  `BSS` byte-wise, calls `jsr _speed_fast` and runs `main`; when `main`
  returns it publishes the return value and parks the CPU (see Running
  the image). No program supplies a private crt0 — `ld65` pulls `crt0.o`
  from the library through the `__STARTUP__` reference.
- `ucgs` — the uC-GS expansion system model: 32-bit `int`/`long`/
  pointers, a three-byte software-stack-pointer cell at DP `$E4`, frames
  on a software stack, `JSR`/`RTS` in bank and `JSL`/`RTL` across banks.
  The uC-GS phase-1 loader pulls the image to `$028000` and enters it
  native (`PB=$02, PC=$8000, DB=$00, D=$0000, S=$01FF`); the program
  signals completion by writing the mailbox cells itself.

## Calling convention

Parameters are passed on the stack in left-to-right order (the first
argument is pushed first), and the last argument is additionally passed
in the `A` register.

`char` is promoted to 16-bit on-stack and in registers, but operations
on it are still 8-bit.

The return value is in `A`; 32-bit results use `A` (bits 0-15) and `X`
(bits 16-31, or the bank byte for a pointer). The caller cleans up the
arguments (`ply` per two-byte slot).

`apple2gs` keeps this convention on the hardware stack. `ucgs` uses the
same register roles but its argument slots are 4-byte little-endian
entries on the software stack. `float`, `double`, `long long` and
variadic calls are clean compile errors on both targets, never compiler
asserts.

## Building the tools

Do not use the upstream `all` target: the other machine libraries are
out of scope and `libsrc/atari/w2cas.s` fails in this tree. Use the
scoped makefile:

```
make -f Makefile.ucgs tools    # bin/{ca65,cc65,ld65,ar65,co65,da65}
make -f Makefile.ucgs lib      # lib/{apple2gs,ucgs}.lib
```

The one-shot driver `cl65` is deliberately not in the scoped list (it
adds nothing 65816-specific beyond launching the three tools); build it
with `make -C src cl65` if you want it in `bin/`.

## Quick start

Hello on the 40x3 console (`apple2gs`):

```c
#include <conio.h>

int main(void)
{
    cputs("HELLO FROM THE 65816");
    return 0;    /* 0 -> done mailbox $03F0 = $A5, see below */
}
```

Compile and link with the three scoped tools (paths relative to the
tool tree, works from any current directory):

```
bin/cc65 -t apple2gs -o hello.s hello.c
bin/ca65 -o hello.o hello.s
bin/ld65 -C cfg/apple2gs.cfg -o hello.bin hello.o lib/apple2gs.lib
```

`hello.bin` is a raw image whose first byte belongs at bank `$00`
offset `$2000`; the linker fills the region to a constant 24576 bytes.
Swap in `-t ucgs` / `cfg/ucgs.cfg` for the expansion-system model (bank
`$02` at `$8000`, see `doc/ucgs.sgml`). If you built `cl65`, the same
thing is one command: `cl65 -t apple2gs -o hello.bin hello.c`; it finds
`cfg/` and `lib/` relative to the binary. `-C <file>` and `-t <name>`
are mutually exclusive — pass a config to override the default one.

## Running the image

The current execution model is a bare image, not an operating-system
program. Something has to place the file at its link address and start
execution at the first byte:

- The uC-GS test harness does this automatically: `make cc65-gs2` in
  the uC-GS repository builds and runs the programs on the pinned
  GSSquared build (ROM 01, 8 MB), loading each image into bank `$00` at
  `$2000`, entering at `$2000`, and reading the completion mailbox
  (`$03F0`: `$A5` pass, `$EE` fail; `$03F2` carries the low byte of
  `main`'s return value; `apple2gs` startup writes them).
- On a real or emulated //gs with a monitor or a binary loader (for
  example a ProDOS bin at `$2000`, or a custom stub under a 16-bit
  launcher), load the image at bank `$00/$2000 and jump there. `apple2gs`
  startup performs the native-mode transition itself, so it does not
  matter whether the hand-off leaves the CPU in emulation or native
  state.

The program never returns to anything: after publishing its status the
image parks the CPU in a loop. Interrupt-driven background work and any
OS service calls are out of scope for the runtime library today.

**GS/OS is not supported yet.** The output is a flat bank-`$00` binary,
not an S16 or any other GS/OS program type, no launcher is shipped, and
nothing in the generated code uses the General Tool Box or GS/OS system
calls. Proper GS/OS support (file type, launch protocol, a memory model
that respects GS/OS address spaces) is tracked as future work in
`uC-GS/docs/cc65-65816-remediation.md`; nothing in this README should be
read as saying otherwise. Until then, "works on the metal" means the
loader/monitor model above.

## Direct page ownership

The compiler and the runtime library own direct page `$C0..$EF`
(`apple2gs`) and `$C0..$F9` (`ucgs`): helper scratch, the console walk
cells, the indirect-call and software-stack staging cells. User code,
C or assembly, must stay out of that window. The authoritative slot
tables are `asminc/apple2gs.inc` and `asminc/ucgs.inc`, and
`test/fork-816/abi_audit.py` checks every generated operand against
them.

## Documentation

`doc/` carries the fork's manual pages. The pages new in this fork are
`doc/apple2gs.sgml` and `doc/ucgs.sgml` (target manuals: memory map,
startup contract, calling convention, divergences), and
`doc/cc65-intern.sgml` gained a "65816 targets" section documenting the
frame layout and the divide/multiply helper ABI that assembly mixed
into a program must honor. `make -C doc html` builds the HTML set where
`linuxdoc`/SGML tools are installed; the source pages are the deliverable.

## Tests

- `test/fork-816/` is the static ABI/shape audit: `make -C test/fork-816`
  runs `abi_audit.py` over the installed tree (calling convention, DP
  slot map, doc parity) and `COVERAGE.md` records what each corpus file
  pins. This gate is the documentation-and-ABI parity check.
- `tests/cc65/` in the uC-GS repository holds the runtime oracle corpus
  (arithmetic, comparisons, switch, frames, statics, pointers, long,
  mul/div, calls, structs), run through `make cc65-gs2`, and the uC-GS
  C snippets through `make ucgs-c`.
- `test/perf/` is the CPU comparison: the same C built `-t apple2 -O`
  and `-t apple2gs -O`, timed at 2.8 MHz; `test/perf/cpu-perf.txt` is
  the recorded run, and `make cpu-perf` in the uC-GS tree rebuilds and
  reruns it.

Status: both targets compile and link today; runtime behavior is
validated only through the pinned GSSquared harness, and a few code
paths (some static/auto initializer frames on `apple2gs`) are under
active bring-up — treat `make cc65-gs2` output as the authority, not
this file.
