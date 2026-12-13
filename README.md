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

# 65816

## Calling Convention

Parameters on stack in left-to-right order (first argument is pushed first), the last argument goes into the A register.

`char` is promoted to 16-bit on-stack and in registers but operations are still 8-bit

The return value is in `A`

The caller has to cleanup the arguments

## long (32 bit)

values of long are stored in A/X

# uC-GS targets (this fork)

This tree adds the machine targets used by the uC-GS project, per
`uC-GS/docs/cc65-iigs.md`. The Merlin32 sources and the GSSquared test
harness in that repository are the machine oracle for everything here.

## Targets

- `apple2gs` — stage A. 65816 native mode (`g_preamble` emits
  `.setcpu "65816"`, `.A16`, `.I16`), `int` 16 bits, near pointers 16 bits,
  code/data/stack in bank `$00`, DP `0`, DBR `0`, hardware stack
  `$1000-$1FFF` with `S = $1FFF`. The checked-in `libsrc/apple2gs/crt0.s`
  owns startup: `S = $1FFF`, a byte BSS clear over `__BSS_RUN__` /
  `__BSS_SIZE__`, and `jsr _speed_fast` (`libsrc/apple2gs/speed.s` sets
  CYAREG bit 7 and the `$03E4` shadow the harnesses read; `_speed_slow`
  is the mirror entry). No program supplies a private crt0 — the old
  `test/perf/crt0_65816.s` is gone and `ld65` pulls `crt0.o` from the
  library through the `__STARTUP__` reference. Link with `cfg/apple2gs.cfg`: one raw
  binary entered at `$2000`, crt0 in `STARTUP`. `float`, `long long` and
  variadic calls are clean compile errors, never compiler asserts.
- `ucgs` — stage B (added later): 32-bit `int`/`long`/pointers, software
  stack at DP `$E4`, `JSL`/`RTL`, loaded at `$028000` by the phase-1 loader.

The 65816 calling convention of the sections above (arguments on the
hardware stack left-to-right, last argument also in `A`, caller pops,
return value in `A`, `A:X` for `long`) is what `apple2gs` keeps.

## Scoped build

Do not use the upstream `all` target (the other machine libraries are out
of scope and `libsrc/atari/w2cas.s` fails in this tree). Use:

```
make -f Makefile.ucgs tools    # bin/{ca65,cc65,ld65,ar65,co65,da65}
make -f Makefile.ucgs lib      # lib/{apple2gs,ucgs}.lib
```

## Tests

`tests/cc65/` in the uC-GS repository holds the 65816 codegen snippets
(arithmetic, comparisons, switch, frames, statics, pointers, long,
mul/div, calls, structs). Execution tests that must run on real firmware
live there too (`make cc65-gs2`, pinned GSSquared, ROM 01, 8 MB).

`test/perf/` is the CPU comparison: the same C built `-t apple2 -O` and
`-t apple2gs -O`, timed at 2.8 MHz. `test/perf/cpu-perf.txt` is the
recorded run. `make cpu-perf` in the uC-GS tree rebuilds and reruns it.
