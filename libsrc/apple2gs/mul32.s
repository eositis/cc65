;
; mul32.s — 32 bit multiply for the apple2gs target.
;
; g_mul calls this with the right hand side long in A (low word) and X
; (high word) and the left hand side long on the stack. With the return
; address of the subroutine on top, the left hand side low word is at
; $3,s and its high word at $5,s. The low word of the product only
; depends on the low operand bits, so signed and unsigned operands use
; this one routine. The result comes back in A (low) and X (high); the
; caller cleans the left hand side off the stack (ply, ply) itself.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul32

        .segment "CODE"

__mul32:
        sta     $00E0           ; rhs low word
        stx     $00E2           ; rhs high word
        lda     $3,s            ; lhs low word
        sta     $00E4
        lda     $5,s            ; lhs high word
        sta     $00E6
        lda     #$0000
        sta     $00E8           ; accumulator low word
        sta     $00EA           ; accumulator high word
        ldx     #$0020          ; 32 shift/add steps
@LLoop: lsr     $00E0           ; rhs >>= 1 across both words
        ror     $00E2
        bcc     @LSkip
        clc
        lda     $00E8
        adc     $00E4
        sta     $00E8
        lda     $00EA
        adc     $00E6
        sta     $00EA           ; addend: acc += lhs
@LSkip: asl     $00E4           ; lhs <<= 1 across both words
        rol     $00E6
        dex
        bne     @LLoop
        lda     $00E8           ; result low word
        ldx     $00EA           ; result high word
        rts
