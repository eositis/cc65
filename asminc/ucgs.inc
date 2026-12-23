; ------------------------------------------------------------------
; ucgs direct-page authority map (remediation item 1.1).
;
; THE authority for data-page $0000 slot usage on the ucgs target
; (stage B).  test/fork-816/abi_audit.py parses the ;SLOT: lines below
; and checks every operand in libsrc/ucgs/*.s, src/cc65/codegen.c and
; the generated assembly for -t ucgs against this table; the slot
; facts come from docs/architecture.md:32-33 and the comments in
; libsrc/ucgs/crt0.s, callind.s, cell.s, div16.s.
;
; Slot-line format: see asminc/apple2gs.inc.
;
; The 65816 runs with D = $0000; the software stack grows down in
; expansion RAM from the pointer cell at $E4.  Generated code does not
; use the hardware stack - frames live in the software stack and are
; addressed through the $EA/$EC staging cells.
; ------------------------------------------------------------------

;WINDOW: $C0-$F9

;SLOT: name=UCGS_RUNTIME addr=$C0 size=32 owner=runtime gen=abi even=yes note=div/mul scratch passed between generated code and the helpers (ucgs helper ABI uses slots, not the stack): div16 dividend $C0, divisor $C4, remainder $C2, signs $D8/$DA, temp $DC; div32 $C0/$C2, $C4/$C6, $C8/$CA/$CC/$CE; mul32 $D0/$D2/$D4/$D6; all 16-bit halves live on even addresses (div16.s:19-21).  Item 2.6 addendum: console.s and the string routines reuse this window as scratch - video walk cell $DD..$DF, row-base word $D4/$D5, string walk cell $D8..$DA, fill byte $D7.  Leaf discipline makes the reuse safe: no library entry calls a div/mul helper and no helper calls back, so a byte in the window is live in exactly one routine at a time; the one library nesting (cputs calls cputc) uses disjoint claims - cputs holds $D8..$DA while cputc owns $DD..$DF and $D4/$D5
UCGS_RUNTIME = $C0

;SLOT: name=UCGS_PTR addr=$E0 size=3 owner=compiler gen=rw note=3-byte indirect call pointer, g_callind -> __callind (architecture.md:33 "$E0 is a 3-byte pointer"); the apple2gs cell at $E0 is 2 bytes - a documented divergence
UCGS_PTR = $E0

;SLOT: name=UCGS_GAP_E3 addr=$E3 size=1 owner=system gen=none note=pad byte between the pointer cell and the SSP cell; nothing may use it, it exists to keep the cells from ever aliasing
UCGS_GAP_E3 = $E3

;SLOT: name=UCGS_SSP addr=$E4 size=3 owner=system gen=rmw note=24-bit software stack pointer cell (architecture.md:32); crt0 seeds it with $031000; emitted code updates it only through the UCGS_AddSSP read-modify-write chain (lda + clc/sec + adc + sta, codegen.c:1059) - never a blind write; a stray write is the bug class of fork commits 6d913fce/e6cf89c1
UCGS_SSP = $E4

;SLOT: name=UCGS_GAP_E7 addr=$E7 size=1 owner=system gen=none note=pad byte between the SSP cell and the temp; nothing may use it
UCGS_GAP_E7 = $E7

;SLOT: name=UCGS_TMP addr=$E8 size=2 owner=compiler gen=rw note=temporary scratch (architecture.md:33 "$E8 is temporary")
UCGS_TMP = $E8

;SLOT: name=UCGS_CELL_LO addr=$EA size=2 owner=compiler gen=rw even=yes note=low halfword of the 24-bit cell staged by UCGS_Stage and consumed by __ldcell/__stcell (cell.s:4)
UCGS_CELL_LO = $EA

;SLOT: name=UCGS_CELL_HI addr=$EC size=2 owner=compiler gen=rw even=yes note=high halfword of the 24-bit cell (cell.s:4)
UCGS_CELL_HI = $EC

;SLOT: name=UCGS_SPILL addr=$EE size=1 owner=compiler gen=rw note=byte spill (UCGS_StA). Unrelated: apple2gs crt0 parks the value $00EE in the DONE mailbox at $03F0 - a mailbox value, not this slot
UCGS_SPILL = $EE

;SLOT: name=UCGS_RESERVED_EF addr=$EF size=1 owner=compiler gen=rw note=reserved
UCGS_RESERVED_EF = $EF

; Spill tail above the page-$00 scratch window: operands here must still
; resolve in this table, but exhaustive coverage is only required through
; $EF, the boundary the apple2gs crt0 comment draws.

;SLOT: name=UCGS_XSTASH addr=$F0 size=1 owner=compiler gen=rw note=X-stash cell; UCGS_AddSSP parks A here across the adjust and restores its incoming value (codegen.c:983, 1061-1062)
UCGS_XSTASH = $F0

;SLOT: name=UCGS_GAP_F1 addr=$F1 size=5 owner=system gen=none note=pad bytes $F1..$F5; nothing may use them
UCGS_GAP_F1 = $F1

;SLOT: name=UCGS_CHAROP_LO addr=$F6 size=2 owner=compiler gen=rw note=char-op merge pair, low halfword (16-bit operand reads $F6 and $F7); codegen.c:1241 "merge the result", :1319 "must not alias the staging registers"
UCGS_CHAROP_LO = $F6

;SLOT: name=UCGS_CHAROP_HI addr=$F8 size=2 owner=compiler gen=rw note=char-op merge pair, carry word above the low halfword (codegen.c:1359-1367)
UCGS_CHAROP_HI = $F8

;SLOT: name=UCGS_ADRBANK addr=$FC size=1 owner=system gen=rw note=runtime image-bank byte (patch 11): every address materializer (g_getimmed label arm, UCGS_StaticCell, UCGS_CopyPair/CopyLastByte walks, g_addaddr_static) loads it instead of emitting a literal bank, so one object image runs in any bank; fork crt0 seeds $02, uC-GS seeds the process image bank (crt0_proc) or the kernel mirror bank ($00). Generated code only reads it; the uC-GS syscall window stops at $FB so $FC stays clear of both windows. Outside the $C0-$EF audit coverage range by design
UCGS_ADRBANK = $FC

; Cross-target divergence ledger: every byte $C0..$EF whose owner class
; (compiler vs runtime/system) differs between asminc/apple2gs.inc and
; asminc/ucgs.inc must appear here, or the audit names it as an
; undocumented "same number, different meaning" collision - the bug
; class of fork commits 6d913fce and e6cf89c1.
;DIVERGENT: addr=$E4 size=3 note=apple2gs keeps $E2..$E9 as swap staging (compiler, writable); ucgs holds $E4..$E6 read-mostly as the software stack pointer cell.  Generated code for one target must never be assembled for the other.
;DIVERGENT: addr=$E3 size=1 note=the apple2gs swap word at $E2 writes this pad byte as its high half; ucgs reserves it unwritten so the SSP cell can never alias its neighbours.
;DIVERGENT: addr=$E7 size=1 note=pad byte rule repeated between the SSP cell and the temp: written by apple2gs swap staging, reserved on ucgs.

; Bank-$00 mailbox and speed-control cells (ucgs_runtime_probe protocol:
; PASS writes $A5 to MB_OUT and parks at DONE, FAIL writes $EE then the
; id to MB_TEXT).  Not data-page slots; listed here so libsrc and the
; probes share one authority (item 2.6).
UCGS_MB_TEXT   = $03E0
UCGS_MB_OUT    = $03F0
UCGS_MB_RETVAL = $03F2
UCGS_MB_SPEED  = $03E4
