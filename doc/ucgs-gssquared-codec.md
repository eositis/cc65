# ucgs / GSSquared machine-codec decision table (SB2a + r22/r23 addendum, machine-verified)

All facts below were established by single-step traces and free-run verdict
runs against the repo-local emulator `uC-GS/third_party/gssquared/build/GSSquared`
(gs2debug protocol, native leaf-flow: DP=0, P=0x04, e=0, S-stack $01FD,
code @ $2000, EXEC breakpoint sink @ $2FFF, verdict mailboxes via
direct32 stores, region dumps via `read_mem`). The emulator's behavior is
the ABI authority; WDC datasheet operand lengths do NOT hold on this core.

## Core identity

The core decodes with a **pure 65C02 opcode/operand-length table**, with
**fixed 16-bit A/X/Y** (operand immediates are always 2 bytes; there are no
width flags, `SEP`/`REP` have no effect on operand widths, `TCD $5B` and
`XCE` are illegal) and 24-bit addressing extensions in exactly two forms:
the **`(d0)` 3-byte cell** (`A7`/`87`) and the **direct32 pair** (`BF` load /
`8F` store). 65816-only opcodes are illegal - do not emit, do not rely on.
`BRK` ($00) vectors to $C07x garbage: a stray operand byte executed as
$00 escapes the guest - the r13..r18 "escape saga" and the r22 `$AB` escape
were both self-inflicted trailing/illegal-length bytes.

**Critical semantics finding (r22/r23):** the arithmetic `(d0)` encodings
(`65/E5/C5/25/05/45 d0` and friends) DO NOT DEREFERENCE. They are the plain
65C02 DP-direct operand = the 16-bit word AT DP+d0..d0+1 (proven for all
six: operand `$2000` staged in the cell + `#imm $0012` produced `$2012`,
the cell's own value, not the pointed-to `$1234`). **Dereferencing exists
only as `A7` (load) / `87` (store).**

## Operand lengths (byte-exact, step-trace proven)

| form | opcodes | length | verdict |
|---|---|---|---|
| #imm16 | `A9/89/C9/A0/C0/69/E9/29/09/49...` | 3 | ok (fixed 16-bit). **EOR exception below** |
| direct page d0 | `A5/85/A2/86/95/B5...` | 2 | ok, 16-bit data at DP+d0..d0+1 |
| arithmetic `(d0)` | `65/E5/C5/25/05/45` | 2 | **NO DEREF** - operand = word at DP+d0 (see Core identity) |
| `(d0)` 3-byte cell | `A7` load / `87` store | 2 | ok: target = **24-bit LE cell** at DP+d0 (all 3 bytes); 16-bit data at [ptr],[ptr+1]. THE dereference |
| direct32 load | **`BF lo mid hi`** | 4 | **ok** (r23: operand `$033000` loaded the word planted at linear `$033000`). Direct 24-bit EA, no deref |
| direct32 store | **`8F lo mid hi`** | 4 | ok: writes 16 bits at addr..addr+1 (mailbox + all verdict stores) |
| direct32 load | `AB` | 1..2 (!) | **ILLEGAL** (r22: `.byt $AB,$00,$30,$03` escaped to $C071 - operand misparse) |
| WDC-load lookalikes | `CF`, `DF` | 4 | 4-byte fetch each, but NOT direct loads (r23 selector runs: read `$0001`/`$0003` where a direct load reads the planted word) - **banned** |
| `(d0),y` | `92` STA / `B2` LDA | 2 | **TRAP - see below** |
| `(d16),y` lookalikes | `93`, `B7` | 2 / unknown | **TRAP** / never fetched intact - do not emit |
| abs16 | `AD` / `8D` | - | ILLEGAL historically (escapes / wrong landing): absolutes use `BF`/`8F` or the cell path |
| branches | rel8 (`F0/D0...`) | 2 | ok, taken-branch pc = pc+2+disp8 verified |
| `CLC/SEC/CLD/SED/CLI/SEI` | `18/38/D8/F8/58/78` | 1 | ok (r23 trace: `18` 1 byte, `38` 1 byte) |
| `JSR abs` / `RTS` | `20 xx xx` / `60` | 3/1 | ok; `RTS` returns via the 3-byte return-address cell at [S],S+1 |
| `JMP abs` | `4C` | 3 | ok |
| `JMP (abs16w)` | `DC` (65C02 indirect, 16-bit target word) | 3 | ok - `__callind` = `jmp [$00E0]` is battery-green |
| `PHA/PLA/PHX/PLX/TAX/TXA` | 16-bit push/pull | 1 | ok (r23 round-trips). Emitter still uses DP staging cells, not S, per frozen ABI |

**EOR exception (r23):** with `.p816/.a16`, ca65's `eor #imm16` mnemonic
encodes the **WDC-native $4B** form, which is not in this core's table.
Raw `$49 lo hi` is proven correct (probed `$1234 ^ $0FF0` = `$1DC4` - and
note `$1DC4` is the arithmetically correct XOR; an earlier "$hex slip" note
in the probe trail was a wrong expectation, not a core defect). **Emitter
rule: emit EOR immediate as raw `$49` bytes.**

## The `(d0),y` family quirk (SB2a final finding)

`92`/`B2` (and `93`) decode as 2-operand `(d0),y`-style, but on this core:

* the pointer is taken as a **16-bit value from cell bytes d0..d0+1** (byte
  d0+2 = bank is ignored -> effective target bank is the data bank, $00),
* **Y is IGNORED** (y=4 store with SSP cell landed at +0 - machine dump:
  `$BEEF` appeared at bank-$00 `$003000`, not `$003004`).

**Emitter rule: NEVER emit `92/93/B2/B7`.** All slot access goes through
the proven `(d0)` staging path.

## Proven primitives (r22/r23 - the SB2b emitter vocabulary)

All of the following ran green in one free-run blob (verdict windows read
back externally), plus step-trace fetch-length confirmation:

1. **Slot load** (SSP = 3-byte LE cell at DP `$E4`/bank byte `$E6`; staging
   cell `$EA`/`$EC`): `lda $E4 [/clc/adc #off | sec/sbc #off] / sta $EA /
   lda $E6 [/adc #$0000] / sta $EC / A7 $EA`. `lda`/`sta` never touch C;
   set `clc`/`sec` immediately before the chain. Same primitive for stores
   with `87 $EA`.
2. **A-store to slot**: stash `sta $EE` -> stage -> `lda $EE` -> `87`;
   **X-store**: stage -> `txa` -> `87` (or `stx $F0` stash variant).
3. **SSP arithmetic** = 24-bit carry chain on the `$E4`/`$E6` cells (push
   4 bytes = `sbc #4`/`sbc #0` chain then two cell stores; drop = add).
   `sta` captures for intermediate results must go to a FREE DP location -
   never onto a live staging cell (r23 RMW block: `A7 $EE / clc / adc #1 /
   sta $52 / 87 $EE / A7 $EE / sta $54` -> both captures `$7857` correct).
4. **Arithmetic after `A7` load**: `69/E9/C9/29/09 #imm16` and DP-direct
   `adc $F6`-style (2-op arithmetic temp at DP `$F6`) - all verified green.
   Two-operand slot-vs-slot: stage1 + `A7` + `sta $F6` + stage2 + `A7` +
   `op $F6`. EOR via raw `$49` only.
5. **Staged read-modify-write** of any bank-$03 slot through a cell: proven
   end-to-end including the read-back.
6. **CF_CHAR sign-extend idiom**: `A7` load, `and #$00ff`, `cmp #$0080`,
   `bcc +2`, `sbc #$0100` - produced `$FF80` / `$007F` correctly.
7. **Flags after `A7`**: N/Z correct for `$0000`/`$8000`/`$1234` - but the
   emitter must not rely on flags across anything but the immediate op.
8. **`pha/pla/phx/plx`** round-trip legal (S stays bank-$00, 16-bit); used
   by legacy 816 codegen and by `pha`-loops, but ucgs C frames keep all
   values in bank-$03 slots per the frozen ABI.
9. **Statics path**: ld65 truncates symbol relocations to 16 bits (smoke
   link: jsr target `$2803C` emitted as `$803C`), so compiler-emitted
   absolute access = `lda #sym` (low 16) -> `sta $EA`, `lda #$0002` (fixed
   payload bank) -> `sta $EC`, then `A7`/`87` - i.e. exactly the slot
   primitive with a compile-time address. `BF`/`8F` with literal 24-bit
   operands stay in hand-written asm (crt0, mailbox, firmware tramp).

## Emitter-visible consequences (SB2b design, all proven)

1. **SW-stack slot access** = stage `SSP + off` into the 3-byte DP cell,
   then `A7`/`87`. Cross-instruction persistence at $03xxxx confirmed
   (callstk leaf oracle `[EF,BE]`, 69/69 battery green; SSP cell itself
   survives whole programs). CF_LONG slot = 2 words: low at off, high at
   off+2; low-16 SSP math bounds the SW window to 64 KB per frame region.
2. **Absolute (static) access** = cell path (item 9 above); `8F`/`BF` for
   hand-written literal addresses only.
3. **Param blocks / SmartPort STATUS buffers must live in bank $00**
   (firmware reads 16-bit-banked low memory); the SW stack at
   $031000/$033000 is compiler-private.
4. `JSR/RTS` remain the call mechanism (S stack, low RAM); `D`/`S` stay in
   bank $00 per the frozen ABI; **DP is $0000 at firmware boot** (trace
   proven - no `TCD` needed and it is illegal anyway).
5. **No `,s` forms exist for ucgs**: S is 16-bit in bank $00/$01 and DP=0,
   so S-relative addressing can never reach the bank-$03 SW stack; every
   apple2gs `,s` site needs a `Target == TGT_UCGS` arm using the staging
   primitives.
6. ucgs DP budget `$EA..$FF`: stage cell `$EA/$EC` (+`$EB/$ED` pad),
   A-stash `$EE`, X-stash `$F0`, g_save cross-call `$F2/$F4` (apple2gs
   `$E2/$E4` would collide with the SSP cells), arithmetic temp `$F6`,
   reserved SSP cells `$E4/$E6`, fptr cell `$E0`.

## Repro artifacts

Microtest lineage r13->r23 (`/tmp/sb2op.s` r23 = terminal battery, runner
`/tmp/sb2run.py [1|2|3]` = CAND selector CF/BF/DF, tracer `/tmp/sb2step.py`):
S0 cell setup; CAND selector-driven `CF/BF/DF` direct32-load probe (plant
selector at DP `$E8`, candidate target planted at `$033000`, result captured
at DP `$62`); P1W = rewrite-path arithmetic battery (z40 window, all eight
ops incl. raw-`$49` EOR green); staged-RMW block (z50 window); P2 push/pull
round-trips; P3 SSP+4 chain + `$BEEF` slot round-trip; P4 CF_CHAR idiom;
P5 flags-after-load. r22 findings: `$AB` escape at `$C071`; arithmetic
`(d0)` no-deref. r23 findings: `BF` = THE direct32 load; `CF`/`DF` banned.
