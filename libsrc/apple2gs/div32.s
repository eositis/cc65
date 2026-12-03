;
; div32.s — 32 bit division for the apple2gs target.
;
; Same contract as div16.s: the divisor arrives in A (low word) and X
; (high word), the dividend sits on the stack at $3,s (low) and $5,s
; (high). Magnitudes are divided, then the quotient gets the xor of the
; operand signs and the remainder follows the dividend sign. __div32
; returns the quotient in A/X, __mod32 the remainder in A/X. The
; caller cleans the stack itself (ply twice).
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div32
        .export         __mod32

        .segment "CODE"

.macro  DIVMOD32_CORE

        sta     $00E4           ; divisor low
        stx     $00E6           ; divisor high
        lda     $3,s            ; dividend
        sta     $00E0
        lda     $5,s
        sta     $00E2
        lda     $00E2
        bpl     @Ldpos
        lda     #$0001
        sta     $00EE           ; dividend was negative
        lda     $00E0
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E0
        lda     $00E2
        eor     #$FFFF
        adc     #$0000          ; add the carry from the low word
        sta     $00E2
        jmp     @Ldnext
@Ldpos: stz     $00EE
@Ldnext:
        txa
        bpl     @Lvpos
        lda     #$0001
        sta     $00EF           ; divisor was negative
        lda     $00E4
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E4
        lda     $00E6
        eor     #$FFFF
        adc     #$0000
        sta     $00E6
        jmp     @Lvnext
@Lvpos: stz     $00EF
@Lvnext:

        lda     #$0000
        sta     $00E8           ; remainder, three words wide so it
        sta     $00EA           ; can hold twice the divisor before the
        sta     $00EC           ; conditional subtract
        ldx     #$0020          ; 32 shift/subtract steps
@Lloop: asl     $00E0           ; shift the dividend through, the
        rol     $00E2           ; quotient accumulates in the low word
        rol     $00E8           ; while the msbs build the remainder
        rol     $00EA
        rol     $00EC
        lda     $00E8
        cmp     $00E4
        lda     $00EA
        sbc     $00E6
        lda     $00EC
        sbc     #$0000          ; carry set if remainder >= divisor
        bcc     @Lskip
        lda     $00E8
        sbc     $00E4
        sta     $00E8
        lda     $00EA
        sbc     $00E6
        sta     $00EA
        lda     $00EC
        sbc     #$0000
        sta     $00EC           ; remainder -= divisor
        inc     $00E0           ; this quotient bit is one
@Lskip: dex
        bne     @Lloop
.endmacro

__div32:
        DIVMOD32_CORE
        lda     $00EE           ; quotient sign is the xor of the
        eor     $00EF           ; operand signs
        beq     @Lqpos
        lda     $00E0
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E0
        lda     $00E2
        eor     #$FFFF
        adc     #$0000
        sta     $00E2
@Lqpos: lda     $00E0
        ldx     $00E2
        rts

__mod32:
        DIVMOD32_CORE
        lda     $00EE           ; remainder follows the dividend sign
        beq     @Lrpos
        lda     $00E8
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E8
        lda     $00EA
        eor     #$FFFF
        adc     #$0000
        sta     $00EA
@Lrpos: lda     $00E8
        ldx     $00EA
        rts
