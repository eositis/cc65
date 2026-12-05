;
; mul32.s — 32 bit multiply for the ucgs target.
;
; Contract with the g_mul arms: the multiplicand is a 4 byte slot at
; [SSP] (little endian, low half first), the multiplier arrives as the
; full primary A (low 16) and X (high 16). __mul32 returns the low 32
; bits of the product in A:X; the caller frees the slot. Signed and
; unsigned operands share the entry: the low 32 bits of a product only
; depend on the low bits of the operands.
;
; Slot access goes through the cell ($EA/$EC, re-staged with the +2
; halfword bump); scratch is the runtime window $C0..$DF: multiplicand
; $C0/$C2, multiplier $C4/$C6, accumulator $C8/$CA. $E4/$E6 are only
; read.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul32

        .import         __ldcell

        .segment "CODE"

__mul32:
        sta $C4                   ; multiplier low half
        stx $C6                   ; multiplier high half
        lda $E4                   ; cell <- [SSP]
        sta $EA
        lda $E6
        sta $EC
        jsr __ldcell              ; low half of multiplicand
        sta $C0
        lda $EA                   ; re-stage +2: high half (no label)
        clc
        adc #$0002
        sta $EA
        jsr __ldcell
        sta $C2
        lda #$0000
        sta $C8                   ; accumulator = 0
        sta $CA
        ldy #$0020                ; 32 shift-add rounds
L1:     lda $C6                   ; multiplier pair ($C6,$C4) >>= 1: the
        lsr a                     ; high half shifts first so its bit 0
        sta $C6                   ; feeds the low half through carry, and
        lda $C4                   ; the bit 0 of the low half — the bit
        ror a                     ; being tested — reaches carry at the
        sta $C4                   ; end of the chain; sta leaves flags
        bcc L2                    ; alone so the branch consumes it now
        lda $C8                   ; acc += multiplicand (32 bit)
        clc
        adc $C0
        sta $C8
        lda $CA
        adc $C2
        sta $CA
L2:     lda $C0                   ; multiplicand <<= 1 (low 32 kept);
        asl a
        sta $C0
        lda $C2
        rol a
        sta $C2
        dey
        bne L1
        lda $C8                   ; result A:X
        ldx $CA
        rts
