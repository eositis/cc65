;
; speed.s - CPU speed soft-switch helpers for the ucgs target (item 2.6).
;
; Same contract as the apple2gs file: CYAREG ($C036) bit 7 picks 1 MHz or
; 2.8 MHz and is read and written through the $E0 shadow view, which
; always sees the Mega II registers even if a program shadowed the soft
; switches; the fast entry records the speed byte at the mailbox shadow
; (UCGS_MB_SPEED) for the harnesses.  SEP #$20 sets the M flag only, so
; X and Y survive in 16-bit mode for the C caller.  The shadow address
; comes from asminc/ucgs.inc, the single authority for the mailbox, per
; remediation item 2.6.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .include "ucgs.inc"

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
        sta     UCGS_MB_SPEED   ; shadow records the REQUESTED speed: a
                                ; read of $E0C036 under GSSquared returns
                                ; unpinned bits, so the shadow must not be
                                ; derived from the CYAREG read value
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
        sta     UCGS_MB_SPEED   ; see _speed_fast: shadow = requested state
        rep     #$20
        .a16
        rts
