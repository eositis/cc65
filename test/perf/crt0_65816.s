;
; Native-mode startup for the 65816 half of the CPU performance test.
;
; Same entry contract as libsrc/apple2gs/crt0.s (E=1 at $2000, CLC/XCE,
; 16-bit registers, direct page 0, data bank 0, 2.8 MHz through
; $E0C036), with the hardware stack at $1FFF so 32-bit frames have the
; room documented for stage A.  The speed byte written is saved at $03E4.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __STARTUP__ : absolute = 1
        .import         _main
        .import         __BSS_RUN__, __BSS_SIZE__

        .segment        "STARTUP"

Start:
        sei
        clc
        xce

        rep     #$30
        .a16
        .i16

        lda     #$1FFF
        tcs

        lda     #$0000
        tcd
        xba

        sep     #$20
        .a8
        lda     $E0C036
        ora     #$80
        sta     $E0C036
        sta     $03E4
        rep     #$20
        .a16

        ; Clear BSS a byte at a time.  Index registers stay 16-bit so a
        ; block larger than one page still clears.
        sep     #$20
        .a8
        ldy     #__BSS_SIZE__
        beq     BssDone
        ldx     #$0000
        lda     #$00
BssLoop:
        sta     __BSS_RUN__,x
        inx
        dey
        bne     BssLoop
BssDone:
        rep     #$20
        .a16
        jsr     _main

        sta     $03F2
        cmp     #$0000
        bne     Failed
        lda     #$00A5
        sta     $03F0
        bra     Forever

Failed:
        lda     #$00EE
        sta     $03F0

Forever:
        bra     Forever

        .segment        "CODE"

        .export         _mark

; void mark(unsigned char id);  the value is the low byte of A.
_mark:
        sep     #$20
        .a8
        sta     $03E0
        rep     #$20
        .a16
        rts
