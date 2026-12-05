;
; cell.s - direct page cell pointer access for the ucgs target.
;
; $EA/$EB hold the low halfword and $EC/$ED the high halfword of a
; 24-bit pointer (the "cell"). The core decodes opcode $A7 as "load the
; 16-bit halfword at the address in the cell into A" and $87 as "store
; the A halfword at the address in the cell"; the operand byte is the
; cell address itself. cc65 codegen cannot emit raw opcode bytes inside
; a function, so g_getstatic/g_putstatic and the frame helpers call
; these two entries instead. jsr/rts leave all processor flags intact,
; so the flag behaviour of the cell op is preserved, and the entries
; touch nothing but A (load) / nothing (store) plus the return address
; on the hardware stack.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __ldcell, __stcell, __nota

        .segment "CODE"

__ldcell:
        .byt    $A7,$EA
        rts

__stcell:
        .byt    $87,$EA
        rts

; eor #$FFFF: ca65 emits the illegal $4B for the mnemonic, so the true
; 65C02 opcode $49 is emitted as raw bytes. A = ~A on return.
__nota:
        .byt    $49,$FF,$FF
        rts
