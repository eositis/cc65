;
; mul16.s — 16 bit multiply for the apple2gs target.
;
; g_mul calls this with the right hand side in A and the left hand side
; on the stack. Because the subroutine adds its own return address, the
; left hand side sits at $3,s. The result is the low word of the
; product in A; the low word depends only on the low operand bits, so
; the very same code serves signed and unsigned multiplies. The caller
; drops the left hand side itself (ply), so the value is left on the
; stack untouched here. X and Y are scratch across the call: the old
; routine already clobbered Y, and the generated code of the call sites
; keeps nothing live in X or Y across jsr __mul16.
;
; Scratch follows the runtime window ($C0..$DF) of the data page map in
; crt0.s; the compiler window ($E0..$EF) is never touched. One slot,
; $C4, holds the shifted multiplicand; the rhs is shifted out in X and
; the accumulator lives in Y, so a round is only a handful of register
; instructions around the one direct page addend access.
;
; The multiplicand is negated once at the top. A round whose bit is set
; then adds with sbc: the lsr that exposed the bit also left the carry
; set, and subtracting -lhs*2^k with that carry is exactly adding
; lhs*2^k, while the asl doubling of a negated multiplicand keeps it
; negated. No clc, no accumulator load, no store.
;
; Two exits cut the average round count well below 16: the loop ends
; when the rhs has shifted out entirely — logical shifts drain a
; negative rhs through all 16 bits, and the modular product needs those
; bits — and it ends once the shifted multiplicand reaches zero,
; because every later add would add zero. The final round needs no
; shift-back or load either: the last lsr sets zero flags along with
; its carry bit, so the last product bit is added straight into A on
; the way out, and a last bit of zero returns the accumulator as is.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul16

        .segment "CODE"

__mul16:
        tax                     ; rhs into the shift register; A free
                                ; for the left hand side
        lda     $3,s            ; left hand side from the caller's frame
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C4           ; -lhs: set rounds subtract it back
        ldy     #$0000          ; accumulator
@Lloop:
        txa
        lsr     a               ; rhs >>= 1; C = the bit under test
        tax                     ; Z says the rhs ran out; C survives
        beq     @Llast          ; this round holds the final bit
        bcc     @Lshift         ; bit zero: nothing to add
        tya
        sbc     $00C4           ; C = 1: acc + lhs*2^k
        tay
@Lshift:
        asl     $00C4           ; lhs <<= 1, still negated
        bne     @Lloop          ; multiplicand zero: the rest adds zero
@Ldone:
        tya                     ; product low word
        rts
@Llast:
        bcc     @Ldone          ; final bit zero: acc is the product
        tya
        sbc     $00C4           ; final bit one: add before doubling
        rts
