; ------------------------------------------------------------------
; apple2gs direct-page authority map (remediation item 1.1).
;
; THE authority for data-page $0000 slot usage on the apple2gs target.
; test/fork-816/abi_audit.py parses the ;SLOT: lines below and checks
; every $00Cx/$00Ex operand in src/cc65/codegen.c, libsrc/apple2gs/*.s
; and the generated assembly for -t apple2gs against this table; the
; per-file comments in libsrc/apple2gs/ describe the same map in prose.
;
; Format:  ;SLOT: name=<sym> addr=$<nn> size=<n> owner=runtime|compiler|system
;              gen=none|rw|ro|abi [even=yes] note=<free text to end of line>
;
;   owner=runtime   written by libsrc routines only (generated code: gen=none)
;   owner=compiler  written by codegen.c-emitted code (gen=rw)
;   owner=system    written by crt0 at boot only; emitted code may only
;                   read-modify-write it (gen=rmw) or not touch it (gen=none)
;   gen=abi         generated code may touch the slot as a call ABI surface
;
; Window rule: runtime bytes and compiler bytes never overlap.  With
; S = $1FFF the hardware stack never reaches page $00, so a C frame
; can never share a byte with this map.
; ------------------------------------------------------------------

;WINDOW: $C0-$EF

;SLOT: name=A2GS_RUNTIME addr=$C0 size=32 owner=runtime gen=none note=mul16, mul32, div16, div32 scratch (leaves, no nesting): div16 dividend $C0, divisor $C4, remainder $C8, carry $CA, signs $D0/$D2; div32 $C0/$C2, $C4/$C6, $C8/$CA/$CC.  Item 2.6 addendum: console.s and the string routines reuse this window as scratch - walk cell $DC/$DD, second walk cell $DA/$DB, fill byte $D7.  Leaf discipline makes the reuse safe: no library entry calls a div/mul helper and no helper calls back, so a byte in the window is live in exactly one routine at a time; the one library nesting (cputs calls cputc) uses disjoint claims - cputs holds $DA/$DB while cputc owns $DC/$DD
A2GS_RUNTIME = $C0

;SLOT: name=A2GS_CALLIND addr=$E0 size=2 owner=compiler gen=rw note=indirect call target, g_callind -> __callind (jmp ($E0))
A2GS_CALLIND = $E0

;SLOT: name=A2GS_SWAP addr=$E2 size=8 owner=compiler gen=rw note=g_swap staging (four words), also the pair saved by g_save/g_restore around calls that cross an expression
A2GS_SWAP = $E2

;SLOT: name=A2GS_STAGE_A addr=$EA size=2 owner=compiler gen=rw note=wide-operand staging word emitted by the arithmetic emitters
A2GS_STAGE_A = $EA

;SLOT: name=A2GS_STAGE_B addr=$EC size=2 owner=compiler gen=rw note=second wide-operand staging word (high half of a staged 32-bit operand)
A2GS_STAGE_B = $EC

;SLOT: name=A2GS_SPILL addr=$EE size=1 owner=compiler gen=rw note=byte spill (g_regchar, g_swap parity byte). Unrelated: crt0 parks the value $00EE in the DONE mailbox at $03F0 when main returns nonzero - that is a mailbox value, not this slot
A2GS_SPILL = $EE

;SLOT: name=A2GS_RESERVED_EF addr=$EF size=1 owner=compiler gen=rw note=reserved; nothing in the target may use $C0..$EF in stage A outside this table
A2GS_RESERVED_EF = $EF

; Bank-$00 mailbox and speed-control cells, reached with long absolute
; forms (D = 0 makes plain absolute work).  Not data-page slots; listed
; here so libsrc can stop hard-coding the addresses (item 2.6).
A2GS_MB_TEXT   = $03E0
A2GS_MB_OUT    = $03F0
A2GS_MB_RETVAL = $03F2
A2GS_MB_SPEED  = $03E4
