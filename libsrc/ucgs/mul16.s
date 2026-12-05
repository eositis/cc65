;
; mul16.s — 16 bit multiply for the ucgs target.
;
; Frozen software stack ABI: operands flow through slots at the address
; held in $E4/$E6 (3 byte software stack pointer, low 16 bits in $E4),
; the primary register is A (bits 0..15) plus X (bits 16..31), and the
; hardware stack is only used by JSR/RTS themselves. Contract with the
; g_mul arms: the multiplicand sits in a slot at [SSP] (the low 16 bits
; are the value), the multiplier arrives in A. __mul16 returns the low
; 16 bits of the product in A with X = 0; the caller frees the slot.
;
; The low 16 bits of a product depend only on the low bits of the
; operands, so signed and unsigned operands share this one entry.
; Scratch lives in the runtime window $C0..$DF; $EA/$EC stage the cell
; pointer and $E4/$E6 are only ever read. The accumulator shifts the
; multiplicand, never the sum, so the truncated low word stays exact.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul16

        .import         __ldcell

        .segment "CODE"

__mul16:
        sta $C4                   ; stash the multiplier
        lda $E4                   ; cell <- [SSP] (full 24 bit SSP)
        sta $EA
        lda $E6
        sta $EC
        jsr __ldcell              ; A = multiplicand low 16
        sta $C0                   ; multiplicand, shifted each round
        ldx $C4                   ; multiplier: bit source
        lda #$0000
        sta $C2                   ; product accumulator
        ldy #$0010                ; 16 shift-add rounds
L1:     txa                       ; next multiplier bit into carry
        lsr a
        tax
        bcc L2
        lda $C2                   ; sum += multiplicand (low 16 kept)
        clc
        adc $C0
        sta $C2
L2:     lda $C0                   ; multiplicand <<= 1 (low 16 kept)
        asl a
        sta $C0
        dey
        bne L1
        lda $C2                   ; result in A, X = 0
        ldx #$0000
        rts
