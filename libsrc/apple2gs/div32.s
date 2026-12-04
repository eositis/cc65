;
; div32.s — 32 bit division for the apple2gs target.
;
; Same contract as div16.s: the divisor arrives in A (low word) and X
; (high word), the dividend sits on the stack at $3,s (low) and $5,s
; (high). __div32 returns the quotient in A/X, __mod32 the remainder in
; A/X; __udiv32 and __umod32 are the unsigned entries that skip every
; sign step. The caller cleans the stack itself (ply twice).
;
; C division truncates toward zero, so the signed core divides the
; magnitudes and applies the signs afterwards: the quotient takes the
; xor of the operand signs, the remainder follows the sign of the
; dividend. Unsigned division is the plain magnitude algorithm, so the
; entries share the stage and core subroutines and differ only in the
; sign capture (signed only) and the sign fixup (signed only).
;
; Scratch follows the runtime window ($C0..$DF) of the data page map in
; crt0.s; the compiler window ($E0..$EF) is never touched. Slots:
; dividend $C0/$C2, divisor $C4/$C6, three word remainder $C8/$CA/$CC,
; operand sign flags $D0 (dividend) and $D2 (divisor). The two flags
; must stay separate words: the sign fixups xor them and branch on the
; whole result, which the old $EE/$EF byte pair aliased into one word
; could not express.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div32
        .export         __mod32
        .export         __udiv32
        .export         __umod32

        .segment "CODE"

; Stage the dividend from the caller's stack. Called one jsr deeper
; than the entry point, so with the two return addresses on top the
; dividend has moved from $3,s/$5,s to $5,s/$7,s. The divisor words
; were stored by the entry itself before the jsr, because A/X hold the
; divisor and __div32_stage loads A.

__div32_stage:
        lda     $5,s
        sta     $00C0           ; dividend low
        lda     $7,s
        sta     $00C2           ; dividend high
        rts

; Capture the operand signs into $D0/$D2 and replace both operands by
; their magnitudes. Called by the signed entries only; the unsigned
; entries never touch the sign flags.

__div32_sign:
        lda     $00C2
        bpl     @Ldpos
        lda     #$0001
        sta     $00D0           ; dividend was negative
        lda     $00C0
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the dividend low
        sta     $00C0
        lda     $00C2
        eor     #$FFFF
        adc     #$0000          ; add the carry from the low word
        sta     $00C2
        jmp     @Ldnext
@Ldpos: stz     $00D0
@Ldnext:
        lda     $00C6
        bpl     @Lvpos
        lda     #$0001
        sta     $00D2           ; divisor was negative
        lda     $00C4
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the divisor low
        sta     $00C4
        lda     $00C6
        eor     #$FFFF
        adc     #$0000
        sta     $00C6
        jmp     @Lvnext
@Lvpos: stz     $00D2
@Lvnext:
        rts

; Divide the magnitudes in $00C0/$00C2 by $00C4/$00C6. Leaves the
; quotient in $00C0/$00C2 and the remainder in $00C8/$CA/$CC. No stack
; references, so it is safe to call at any depth.

__div32_core:
        lda     #$0000
        sta     $00C8           ; remainder, three words wide so it
        sta     $00CA           ; can hold twice the divisor before the
        sta     $00CC           ; conditional subtract
        ldx     #$0020          ; 32 shift/subtract steps
@Lloop: asl     $00C0           ; shift the dividend through, the
        rol     $00C2           ; quotient accumulates in the vacated
        rol     $00C8           ; low words while the msbs build the
        rol     $00CA           ; remainder; a left shift chains low
        rol     $00CC           ; word first, so this order is right
        lda     $00C8
        cmp     $00C4
        lda     $00CA
        sbc     $00C6
        lda     $00CC
        sbc     #$0000          ; carry set if remainder >= divisor
        bcc     @Lskip
        lda     $00C8
        sbc     $00C4
        sta     $00C8
        lda     $00CA
        sbc     $00C6
        sta     $00CA
        lda     $00CC
        sbc     #$0000
        sta     $00CC           ; remainder -= divisor
        inc     $00C0           ; this quotient bit is one
@Lskip: dex
        bne     @Lloop
        rts

; Signed entries: stage, capture signs, divide, fix up the sign.

__div32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_stage
        jsr     __div32_sign
        jsr     __div32_core
        lda     $00D0           ; quotient sign is the xor of the
        eor     $00D2           ; operand signs
        beq     @Lqpos
        lda     $00C0
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C0
        lda     $00C2
        eor     #$FFFF
        adc     #$0000
        sta     $00C2
@Lqpos: lda     $00C0
        ldx     $00C2
        rts

__mod32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_stage
        jsr     __div32_sign
        jsr     __div32_core
; The remainder is always smaller than the magnitude of the divisor,
; so it fits in $C8/$CA and the third remainder word is zero here.
        lda     $00D0           ; remainder follows the dividend sign
        beq     @Lrpos
        lda     $00C8
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C8
        lda     $00CA
        eor     #$FFFF
        adc     #$0000
        sta     $00CA
@Lrpos: lda     $00C8
        ldx     $00CA
        rts

; Unsigned entries: magnitude division is the whole algorithm; skip
; __div32_sign and both sign fixups. A dividend with bit 31 set (for example
; 3000000000) must NOT be negated here — that is exactly the failure
; the unsigned entries exist to prevent.

__udiv32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_stage
        jsr     __div32_core
        lda     $00C0
        ldx     $00C2
        rts

__umod32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_stage
        jsr     __div32_core
        lda     $00C8
        ldx     $00CA
        rts
