;
; div16.s — 16 bit division for the ucgs target.
;
; Contract with the g_div and g_mod arms: the dividend is a slot at
; [SSP] (low 16 bits are the value), the divisor arrives in A. The
; unsigned entries __udiv16/__umod16 and the signed entries
; __div16/__mod16 return quotient or remainder in A with X = 0; the
; caller frees the slot. C division truncates toward zero: the signed
; entries take magnitudes, run the shared unsigned core, then negate
; the quotient when the operand signs differ and the remainder with
; the sign of the dividend. Negation is arithmetic (zero minus the
; value), never an xor idiom, and the sign-xor of the two 0/1 flags is
; an add plus a compare, so no illegal opcodes appear anywhere.
;
; The core is 16 rounds of shift-subtract long division: one dividend
; bit per round shifts into a 16 bit remainder whose overflow becomes
; the 17th bit carried in C; when it is set the subtraction is forced
; (a 17 bit remainder always exceeds the 16 bit divisor). The quotient
; shifts in through X. Scratch: dividend $C0, divisor $C4, remainder
; $C2, quotient X, signs $D8/$DA, temp $DC, all even. JSR/RTS preserve all flags;
; $EA/$EC stage the cell, $E4/$E6 are read only.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div16
        .export         __mod16
        .export         __udiv16
        .export         __umod16

        .import         __ldcell

        .segment "CODE"

__udiv16:
        sta $C4                   ; divisor
        jsr Lstage                ; A = dividend from [SSP]
        sta $C0
        jsr Lcore
        txa                       ; quotient
        ldx #$0000
        rts

__umod16:
        sta $C4
        jsr Lstage
        sta $C0
        jsr Lcore
        lda $C2                   ; remainder
        ldx #$0000
        rts

__div16:
        sta $C4
        jsr Lstage
        bpl L1                    ; dividend sign
        jsr LnegA
        sta $DC
        lda #$0001
        sta $D8
        lda $DC
        clc
        bcc L2
L1:     sta $DC
        lda #$0000
        sta $D8
        lda $DC
L2:     sta $C0
        lda $C4                   ; divisor sign
        bpl L3
        jsr LnegA
        sta $C4
        lda #$0001
        sta $DA
        clc
        bcc L4
L3:     lda #$0000
        sta $DA
L4:     jsr Lcore
        txa                       ; quotient magnitude
        sta $DC
        clc                       ; differ when exactly one sign flag is 1
        lda $D8
        adc $DA
        cmp #$0001
        bne L5
        lda $DC
        jsr LnegA
        sta $DC
L5:     lda $DC
        ldx #$0000
        rts

__mod16:
        sta $C4
        jsr Lstage
        bpl L6                    ; dividend sign only
        jsr LnegA
        sta $DC
        lda #$0001
        sta $D8
        lda $DC
        clc
        bcc L7
L6:     sta $DC
        lda #$0000
        sta $D8
        lda $DC
L7:     sta $C0
        lda $C4                   ; divisor magnitude too (result sign
        bpl L9m                   ; still follows the dividend only)
        jsr LnegA
        sta $C4
L9m:    jsr Lcore
        lda $D8
        bne L8
        lda $C2
        ldx #$0000
        rts
L8:     lda $C2
        jsr LnegA
        ldx #$0000
        rts

; --- shared core and helpers ----------------------------------------

Lstage: lda $E4                   ; cell <- [SSP] (24 bit SSP)
        sta $EA
        lda $E6
        sta $EC
        jsr __ldcell              ; A = [cell] = dividend
        rts

LnegA:  sta $DC                   ; A = 0 - A (arithmetic negate)
        lda #$0000
        sec
        sbc $DC
        rts

Lcore:  ldx #$0000                ; quotient accumulator
        ldy #$0010                ; 16 rounds
        lda #$0000
        sta $C2                   ; remainder = 0
L16:    lda $C0                   ; next dividend bit into the remainder
        asl a
        sta $C0
        lda $C2
        rol a
        sta $C2                   ; C = 17th bit of the remainder
        bcs Lf
        sec
        lda $C2
        sbc $C4
        bcc Lb
        sta $C2                   ; subtract ok, C = 1: quotient bit 1
        bcs Lb
Lf:     lda $C2                   ; 17th bit set: subtraction is forced
        sbc $C4
        sta $C2
        sec
Lb:     txa                       ; quotient bit into X
        rol a
        tax
        dey
        bne L16
        rts
