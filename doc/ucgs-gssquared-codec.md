# ucgs / GSSquared machine-codec decision table (SB2a, machine-verified)

All facts below were established by single-step traces and free-run verdict
runs against the repo-local emulator `uC-GS/third_party/gssquared/build/GSSquared`
(gs2debug protocol, native leaf-flow: DP=0, P=0x04, e=0, S-stack $01FD,
code @ $2000, EXEC breakpoint sink @ $2FFF, 24-bit verdict mailboxes via
direct32 stores, region dumps via `read_mem`). The emulator's behavior is
the ABI authority; WDC datasheet operand lengths do NOT hold on this core.

## Core identity

The core decodes with a **pure 65C02 opcode/operand-length table**, with
**fixed 16-bit A/X** (operand immediates are always 2 bytes; there are no
width flags, `SEP`/`REP` have no effect on operand widths) and 24-bit
addressing extensions in specific modes. 65816-only opcodes (`TCD $5B`,
`XCE`, long-accumulator forms) are **illegal** — do not emit, do not rely
on. `BRK` ($00) vectors to $C07x garbage: a stray operand byte executed as
$00 escapes the guest — the entire r13..r18 "escape saga" was self-inflicted
trailing `00` operand bytes.

## Operand lengths (byte-exact, step-trace proven)

| form | opcodes | length | verdict |
|---|---|---|---|
| #imm16 | `A9/89/C9/A0/C0...` | 3 | ok (fixed 16-bit) |
| direct page d0 | `A5/85/A2/82/A6/86/95/B5...` | 2 | ok, 16-bit data at DP+d0..d0+1 |
| `(d0)` — 3-byte cell | `A7` load / `87` store | 2 | ok: target = **24-bit LE cell** at DP+d0 (all 3 bytes), 16-bit data write lands at [ptr], [ptr+1] |
| direct32 | `AB` load / `8F` store | 4 | ok: operand = 24-bit address; store writes 16 bits (lo16 at addr..addr+1) |
| `(d0),y` | `92` STA / `B2` LDA | 2 | **TRAP — see below** |
| `(d16),y`-mnemonic | `93` | 2 (!) | **TRAP — core lacks the 3-operand (d16),y form** |
| `(d16),y`-mnemonic | `B7` | unknown (never fetched intact) | do not emit |
| abs16 | `AD` / `8D` | — | ILLEGAL historically (escapes / wrong landing): use `8F`/`AB` direct32 for absolutes |
| branches | rel8 (`F0/D0...`) | 2 | ok, taken-branch pc verified |
| `JSR abs` / `RTS` | `20 xx xx` / `60` | 3/1 | ok; `RTS` returns to 3-byte cell at [S],S+1 = low main-RAM |
| `JMP abs` | `4C` | 3 | ok |
| `JMP (abs16w)` | `DC` (65C02 indirect, 16-bit target word) | 3 | ok — `__callind` = `jmp [$00E0]` is battery-green |

## The `(d0),y` family quirk (SB2a final finding)

`92`/`B2` (and `93`) decode as 2-operand `(d0),y`-style, but on this core:

* the pointer is taken as a **16-bit value from cell bytes d0..d0+1** (byte
  d0+2 = bank is ignored → effective target bank is the data bank, $00),
* **Y is IGNORED** (y=4 store with SSP cell landed at +0 — machine dump:
  `$BEEF` appeared at bank-$00 `$003000`, not `$003004`).

Store and load are mutually symmetric (round-trips "pass"), which is what
made free-run results look contradictory until region dumps exposed the
landing site. **Emitter rule: NEVER emit `92/93/B2/B7`.** All slot access
goes through the proven `(d0)` staging path.

## Emitter-visible consequences (SB2b design, all proven)

1. **SW-stack slot access** = stage `SSP + off` into a 3-byte DP cell
   (two 16-bit stores: lo16→cell, byte3→cell+2, from `$0003`), then `A7`
   (load) / `87` (store). Cross-instruction persistence at $03xxxx
   confirmed (callstk leaf oracle `[EF,BE]`, 69/69 battery green; SSP cell
   itself survives whole programs).
2. **Absolute (static) access** = `8F lo hi bank` / `AB lo hi bank`
   direct32 (4-byte operand = the address). This is also the only
   externally-visible channel that `read_mem` sees reliably (mailbox).
3. **Pointer loads from statics** = direct32 into DP cell is not needed;
   load via `AB` then re-stage, or direct cell writes via `85` pairs.
4. **Param blocks / SmartPort STATUS buffers must live in bank $00**
   (firmware side reads 16-bit-banked low memory); the SW stack at
   $031000/$033000 is compiler-private: internal `(d0)`-family consistency
   is all it requires.
5. `JSR/RTS` remain the call mechanism (S stack, low RAM); `D`/`S` stay in
   bank $00 per the frozen ABI; **DP is $0000 at firmware boot** (trace
   proven — no `TCD` needed and it is illegal anyway).
6. `pha`-relative inline sequences on 816 need +2 (16-bit push); the ucgs
   emitter avoids `pha`/`pla` for values by using DP staging cells at
   `$EA..$FF` (g_* staging) instead — apple2gs `$E2/$E4` staging stays
   untouched.

## Repro artifacts

Microtest lineage r13→r22 (`/tmp/sb2op.s` r22 = terminal battery, runner
`/tmp/sb2run.py`, tracer `/tmp/sb2step.py`): S1 `(d0)` round-trip pass,
S2 `(d0),y`-round-trip-pass-but-wrong-site revealed by `$003000` dump,
`93` 2-op fetch escape, `B7` untestable (do not emit).
