;
; mul16.s — 16 bit multiply for the apple2gs target.
;
; g_mul calls this with the right hand side in A and the left hand side
; on the stack. Because the subroutine adds its own return address, the
; left hand side sits at $3,s. The result is the low word of the
; product in A; the low word depends only on the low operand bits, so
; the very same code serves signed and unsigned multiplies. The caller
; drops the left hand side itself (ply), so the value is left on the
; stack untouched here.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul16

        .segment "CODE"

__mul16:
        sta     $00E2           ; right hand side
        lda     $3,s            ; left hand side from the caller's frame
        sta     $00E4
        lda     #$0000
        sta     $00E6           ; accumulator = 0
        ldy     #$0010          ; 16 shift/add steps
@LLoop: lsr     $00E2           ; shift out the next rhs bit into C
        bcc     @LSkip
        clc
        lda     $00E6
        adc     $00E4
        sta     $00E6           ; addend: acc += lhs
@LSkip: asl     $00E4           ; lhs <<= 1
        dey
        bne     @LLoop
        lda     $00E6           ; low word of the product
        rts
