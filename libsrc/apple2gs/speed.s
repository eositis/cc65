;
; speed.s — CPU speed soft-switch helpers for the apple2gs target.
;
; CYAREG ($C036) bit 7 selects 1 MHz or 2.8 MHz.  The register is read
; and written through the $E0 shadow view, because a previous program
; may have shadowed the bank 0 soft switches through $C035 bit 6, and
; $E0/$E1 always see the Mega II registers directly.
;
; The soft switch takes one byte, so the accumulator goes 8 bit for the
; access: SEP #$20 sets the M flag only (bit 5 of P); X and Y stay 16
; bit, which is why a C caller's index registers survive the call and
; why the startup's BSS clear can run under the same flag state.  The
; .a8 directive makes ca65 encode the one byte immediate for the
; temporary 8 bit accumulator; without it the assembler emits a 16 bit
; operand for ora #$80 and the dangling high byte executes as BRK.
;
; The fast entry also records the speed byte at the mailbox shadow the
; test harnesses read.  The shadow stores the REQUESTED speed (a plain
; $80/$00), never a CYAREG readback: the read at $E0C036 is not pinned
; on every emulator, so derived bits could be garbage (item 2.6).
; The address comes from asminc/apple2gs.inc, the single authority.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .include "apple2gs.inc"

        .export         _speed_fast
        .export         _speed_slow

        .segment "CODE"

_speed_fast:
        sep     #$20            ; M = 1: A is 8 bit, X/Y stay 16 bit
        .a8
        lda     $E0C036         ; 24 bit addressing, 8 bit load ($AF)
        ora     #$80            ; CYAREG bit 7: 2.8 MHz
        sta     $E0C036         ; 8 bit store ($8F)
        lda     #$80
        sta     A2GS_MB_SPEED   ; shadow = requested speed, not a readback
        rep     #$20            ; M = 0: A back to 16 bit
        .a16
        rts

_speed_slow:
        sep     #$20
        .a8
        lda     $E0C036
        and     #$7F            ; CYAREG bit 7 clear: 1 MHz
        sta     $E0C036
        lda     #$00
        sta     A2GS_MB_SPEED   ; see _speed_fast: shadow = requested state
        rep     #$20
        .a16
        rts