;
; Emulation-mode startup for the 6502 half of the CPU performance test.
;
; Entered at $2000 with E=1.  Forces emulation, sets the IIgs fast speed
; (2.8 MHz) through $E0C036, clears BSS, points the cc65 software stack
; at the STACK memory area, and calls main.  A zero return stores $A5
; at $03F0.  The speed byte actually written is saved at $03E4.
;

        .setcpu "65816"
        .p816
        .a8
        .i8

        .export         __STARTUP__ : absolute = 1
        .import         _main
        .import         zerobss
        .import         __BSS_RUN__, __BSS_SIZE__
        .import         __STACK_START__, __STACK_SIZE__
        .include        "zeropage.inc"

        .segment        "STARTUP"

Start:
        sei
        sec
        xce                     ; Stay in emulation mode

        ldx     #$FF
        txs                     ; Hardware stack at $01FF

        ; CYAREG bit 7, via the bank $E0 view.  Absolute long is legal
        ; on the 65816 while the processor is emulating a 6502, and it
        ; still reaches the soft switch if $C035 has shadowed bank 0.
        lda     $E0C036
        ora     #$80
        sta     $E0C036
        sta     $03E4

        jsr     zerobss

        lda     #<(__STACK_START__ + __STACK_SIZE__)
        sta     sp
        lda     #>(__STACK_START__ + __STACK_SIZE__)
        sta     sp+1

        jsr     _main

        cpx     #$00
        bne     Failed
        cmp     #$00
        bne     Failed
        lda     #$A5
        sta     $03F0
        jmp     Forever

Failed:
        sta     $03F2
        lda     #$EE
        sta     $03F0

Forever:
        jmp     Forever

        .segment        "CODE"

        .export         _mark

; void mark(unsigned char id);  id arrives in A (cc65 fastcall).
_mark:
        sta     $03E0
        rts
