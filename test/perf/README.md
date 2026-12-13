# CPU performance comparison

One C program, two code generators from this tree, both with `-O`:

- `cc65 -t apple2` — ordinary cc65. 6502 code, cc65 software stack, run on the Apple IIgs in emulation mode.
- `cc65 -t apple2gs` — native 65816. 16-bit A/X/Y, hardware stack.

`float` and `long long` are compile errors here. The higher-precision kernels are 32-bit `long` arithmetic and a 16.16 multiply built from 16-bit partial products.

`cpu.c` brackets each kernel with `mark()`, an 8-bit store to `$03E0`. The first interval is empty so the harness can subtract the marker. Checksums are unsigned longs at `$0300` and must match across the two builds. `mark` lives in `leaf.c` as a plain C function, so both halves run the same marker source; no private crt0 is in either link. The library `apple2gs` crt0 owns startup for the 816 image: `S = $1FFF`, BSS clear, and the speed byte with its `$03E4` shadow, all in one place.

## Run

The pinned GSSquared binary and the debug client live in the sibling `uC-GS` tree. From that directory:

```
make cpu-perf
```

That builds `apple2.lib` if needed, links both images, and runs them on ROM 01 at the stock 2.8 MHz fast speed (CYAREG bit 7). A fresh table is written to `uC-GS/build/cpu-perf.txt`.

`cpu-perf.txt` in this directory is the run from 2026-12-09 (re-recorded after the crt0 `S = $1FFF` fix and the `mark` move into `leaf.c`). Checksums matched. The 65816 image took 3,415,234 cycles against 6,750,871 for the 6502 image (1.98x), which is 1.22 s versus 2.41 s of guest time; the 65816 cycle count is unchanged from the 2026-12-06 run, and the 6502 total shifts slightly because the shared C `mark` costs more than the old hand-written stubs. Signed 16-bit divide was slower on the 65816. The notes on what still does not compile are in `uC-GS/docs/plan.md` (phase 3) and `uC-GS/docs/cc65-iigs.md`.
