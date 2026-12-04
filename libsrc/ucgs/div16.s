;
; div16.s — 16 bit division for the apple2gs target.
;
; g_div and g_mod call these with the divisor in A and the dividend on
; the stack. With the return address of the subroutine on top, the
; dividend sits at $3,s. __div16 returns the quotient in A, __mod16 the
; remainder in A; __udiv16 and __umod16 are the unsigned entries that
; skip every sign step. The caller cleans the stack itself (ply).
;
; C division truncates toward zero, so the signed core divides the
; magnitudes and applies the signs afterwards: the quotient takes the
; xor of the operand signs, the remainder follows the sign of the
; dividend. Unsigned division is the plain magnitude algorithm, so the
; entries share the stage and core subroutines and differ only in the
; sign capture (signed only) and the sign fixup (signed only).
;
; Scratch follows the runtime window ($C0..$DF) of the data page map in
; crt0.s; the compiler window ($E0..$EF) is never touched. The slots
; match div32.s: dividend $C0, divisor $C4, remainder $C8, remainder
; carry bit $CA, operand sign flags $D0 (dividend) and $D2 (divisor).
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div16
        .export         __mod16
        .export         __udiv16
        .export         __umod16

        .segment "CODE"

; Stage the dividend from the caller's stack. Called one jsr deeper than
; the entry point, so with the two return addresses on top the dividend
; has moved from $3,s to $5,s. The divisor was stored by the entry
; itself before the jsr, because A is the divisor and __div16_stage loads A.

__div16_stage:
        lda     $5,s
        sta     $00C0           ; dividend
        rts

; Capture the operand signs into $D0/$D2 and replace both operands by
; their magnitudes. Called by the signed entries only; the unsigned
; entries never touch the sign flags.

__div16_sign:
        lda     $00C0
        bpl     @Ldpos
        lda     #$0001
        sta     $00D0           ; dividend was negative
        lda     $00C0
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the dividend
        sta     $00C0
        jmp     @Ldnext
@Ldpos: stz     $00D0
@Ldnext:
        lda     $00C4
        bpl     @Lvpos
        lda     #$0001
        sta     $00D2           ; divisor was negative
        lda     $00C4
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the divisor
        sta     $00C4
        jmp     @Lvnext
@Lvpos: stz     $00D2
@Lvnext:
        rts

; Divide the magnitudes in $00C0 by $00C4. Leaves the quotient in
; $00C0 and the remainder in $00C8/$00CA. No stack references, so it is
; safe to call at any depth.

__div16_core:
        lda     #$0000
        sta     $00C8           ; remainder low
        sta     $00CA           ; remainder overflow bit
        ldx     #$0010          ; 16 shift/subtract steps
@Lloop: asl     $00C0           ; shift the dividend, collecting the
        rol     $00C8           ; quotient bits back in the vacated low
        rol     $00CA           ; bits while the msbs build the
        lda     $00C8           ; remainder; a left shift chains low
        cmp     $00C4           ; word first, so this order is right
        lda     $00CA
        sbc     #$0000          ; carry set if remainder >= divisor
        bcc     @Lskip
        lda     $00C8
        sbc     $00C4
        sta     $00C8
        lda     $00CA
        sbc     #$0000
        sta     $00CA           ; remainder -= divisor
        inc     $00C0           ; this quotient bit is one
@Lskip: dex
        bne     @Lloop
        rts

; Signed entries: stage, capture signs, divide, fix up the sign.

__div16:
        sta     $00C4           ; divisor
        jsr     __div16_stage
        jsr     __div16_sign
        jsr     __div16_core
        lda     $00D0           ; quotient sign is the xor of the
        eor     $00D2           ; operand signs
        beq     @Lqpos
        lda     $00C0
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C0
@Lqpos: lda     $00C0
        rts

__mod16:
        sta     $00C4           ; divisor
        jsr     __div16_stage
        jsr     __div16_sign
        jsr     __div16_core
        lda     $00D0           ; remainder follows the dividend sign
        beq     @Lrpos
        lda     $00C8
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C8
@Lrpos: lda     $00C8
        rts

; Unsigned entries: magnitude division is the whole algorithm; skip
; __div16_sign and both sign fixups.

__udiv16:
        sta     $00C4           ; divisor
        jsr     __div16_stage
        jsr     __div16_core
        lda     $00C0
        rts

__umod16:
        sta     $00C4           ; divisor
        jsr     __div16_stage
        jsr     __div16_core
        lda     $00C8
        rts
