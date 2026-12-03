;
; div16.s — 16 bit division for the apple2gs target.
;
; g_div and g_mod call these with the divisor in A and the dividend on
; the stack. With the return address of the subroutine on top, the
; dividend sits at $3,s. C division truncates toward zero, so the core
; divides the magnitudes and the signs are applied afterwards: the
; quotient takes the xor of the operand signs, the remainder follows
; the sign of the dividend. __div16 returns the quotient in A, __mod16
; the remainder in A. The caller cleans the stack itself (ply).
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div16
        .export         __mod16

        .segment "CODE"

; The core leaves the quotient in $00E0 and the remainder in $00E6; it
; is instantiated once per entry point.

.macro  DIVMOD16_CORE

        sta     $00E2           ; divisor
        lda     $3,s            ; dividend
        sta     $00E0
        bpl     @Ldpos
        lda     #$0001
        sta     $00EE           ; dividend was negative
        lda     $00E0
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the dividend
        sta     $00E0
        jmp     @Ldnext
@Ldpos: stz     $00EE
@Ldnext:
        lda     $00E2
        bpl     @Lvpos
        lda     #$0001
        sta     $00EC           ; divisor was negative
        lda     $00E2
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the divisor
        sta     $00E2
        jmp     @Lvnext
@Lvpos: stz     $00EC
@Lvnext:

        lda     #$0000
        sta     $00E6           ; remainder low
        sta     $00E8           ; remainder overflow bit
        ldx     #$0010          ; 16 shift/subtract steps
@Lloop: asl     $00E0           ; shift the dividend, collecting the
        rol     $00E6           ; quotient bits back in the vacated low
        rol     $00E8           ; bits while the msbs build the remainder
        lda     $00E6
        cmp     $00E2
        lda     $00E8
        sbc     #$0000          ; carry set if remainder >= divisor
        bcc     @Lskip
        lda     $00E6
        sbc     $00E2
        sta     $00E6
        lda     $00E8
        sbc     #$0000
        sta     $00E8           ; remainder -= divisor
        inc     $00E0           ; this quotient bit is one
@Lskip: dex
        bne     @Lloop
.endmacro

__div16:
        DIVMOD16_CORE
        lda     $00EE           ; quotient sign is the xor of the
        eor     $00EC           ; operand signs
        beq     @Lqpos
        lda     $00E0
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E0
@Lqpos: lda     $00E0
        rts

__mod16:
        DIVMOD16_CORE
        lda     $00EE           ; remainder follows the dividend sign
        beq     @Lrpos
        lda     $00E6
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00E6
@Lrpos: lda     $00E6
        rts
