;
; div32.s — 32 bit division for the ucgs target.
;
; Contract with the g_div and g_mod arms: the dividend is a 4 byte slot
; at [SSP] (little endian), the divisor arrives as the full primary A
; (low 16) and X (high 16). __udiv32/__div32 return the quotient in A:X,
; __umod32/__mod32 the remainder in A:X; the caller frees the slot.
; Signed entries divide magnitudes and fix signs afterwards: quotient
; takes the xor of the operand signs, the remainder follows the
; dividend. All negation is arithmetic (zero minus the value) and the
; sign xor is add-plus-compare, so no xor opcode is emitted anywhere.
;
; Core: 32 rounds of shift-subtract long division. One dividend bit per
; round shifts into the 32 bit remainder whose overflow becomes the
; 33rd bit carried in C; with that bit set the subtraction is forced,
; otherwise a borrow skips it. The quotient shifts in through $CC/$CD.
; Scratch map: dividend $C0/$C2, divisor $C4/$C6, remainder $C8/$CA,
; quotient $CC/$CD, signs $CE/$CF, temps $D0/$D1. The cell ($EA/$EC)
; stages the slot halves; $E4/$E6 are read only; JSR/RTS preserve flags.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div32
        .export         __mod32
        .export         __udiv32
        .export         __umod32

        .import         __ldcell

        .segment "CODE"

__udiv32:
        sta $C4                   ; divisor low, high
        stx $C6
        jsr Lstage2               ; dividend halves from [SSP], [SSP]+2
        jsr Lcore32
        lda $CC
        ldx $CD
        rts

__umod32:
        sta $C4
        stx $C6
        jsr Lstage2
        jsr Lcore32
        lda $C8
        ldx $CA
        rts

__div32:
        sta $C4
        stx $C6
        jsr Lstage2
        lda $C0                   ; dividend sign
        bpl L1
        jsr LngD
        lda #$0001
        sta $CE
        clc
        bcc L2
L1:     lda #$0000
        sta $CE
L2:     lda $C4                   ; divisor sign
        bpl L3
        jsr LngV
        lda #$0001
        sta $CF
        clc
        bcc L4
L3:     lda #$0000
        sta $CF
L4:     jsr Lcore32
        clc                       ; negate quotient when signs differ
        lda $CE
        adc $CF
        cmp #$0001
        bne L5
        jsr LngQ
L5:     lda $CC
        ldx $CD
        rts

__mod32:
        sta $C4
        stx $C6
        jsr Lstage2
        lda $C0                   ; dividend sign only
        bpl L6
        jsr LngD
        lda #$0001
        sta $CE
        clc
        bcc L7
L6:     lda #$0000
        sta $CE
L7:     jsr Lcore32
        lda $CE
        bne L8
        lda $C8
        ldx $CA
        rts
L8:     jsr LngR
        lda $C8
        ldx $CA
        rts

; --- shared core and helpers ----------------------------------------

Lstage2:
        lda $E4                   ; cell <- [SSP] (24 bit SSP)
        sta $EA
        lda $E6
        sta $EC
        jsr __ldcell              ; low half
        sta $C0
        lda $EA                   ; re-stage +2 without relabeling
        clc
        adc #$0002
        sta $EA
        jsr __ldcell              ; high half
        sta $C2
        rts

LngD:   lda $C0                   ; in-place negate of dividend
        sta $D0
        lda $C2
        sta $D1
        lda #$0000
        sec
        sbc $D0
        sta $C0
        lda #$0000
        sbc $D1
        sta $C2
        rts

LngV:   lda $C4                   ; in-place negate of divisor
        sta $D0
        lda $C6
        sta $D1
        lda #$0000
        sec
        sbc $D0
        sta $C4
        lda #$0000
        sbc $D1
        sta $C6
        rts

LngQ:   lda $CC                   ; in-place negate of quotient
        sta $D0
        lda $CD
        sta $D1
        lda #$0000
        sec
        sbc $D0
        sta $CC
        lda #$0000
        sbc $D1
        sta $CD
        rts

LngR:   lda $C8                   ; in-place negate of remainder
        sta $D0
        lda $CA
        sta $D1
        lda #$0000
        sec
        sbc $D0
        sta $C8
        lda #$0000
        sbc $D1
        sta $CA
        rts

Lcore32:
        lda #$0000                ; remainder and quotient = 0
        sta $C8
        sta $CA
        sta $CC
        sta $CD
        ldy #$0020                ; 32 rounds
L32:    lda $C0                   ; dividend pair <<= 1, top bit to C
        asl a
        sta $C0
        lda $C2
        rol a
        sta $C2
        lda $C8                   ; bit into remainder pair, overflow to C
        rol a
        sta $C8
        lda $CA
        rol a
        sta $CA                   ; C = 33rd bit of the remainder
        bcs Lf32
        sec                       ; rem -= div, probe for borrow
        lda $C8
        sbc $C4
        tax
        lda $CA
        sbc $C6
        bcc Lsk32
        stx $C8
        sta $CA                   ; C = 1: quotient bit 1
        bcs Lb32
Lsk32:  clc                       ; borrow: remainder kept, quotient bit 0
        bcs Lb32                  ; always taken, forward only
Lf32:   lda $C8                   ; 33rd bit set: subtraction is forced
        sbc $C4
        sta $C8
        lda $CA
        sbc $C6
        sta $CA
        sec
        bcs Lb32                  ; always taken, forward only
Lb32:   lda $CC                   ; quotient bit into $CC/$CD
        rol a
        sta $CC
        lda $CD
        rol a
        sta $CD
        dey
        bne L32
        rts
