;
; tst32.s — 32 bit truth test for the apple2gs target.
;
; g_test (CF_LONG) reaches here with the value in A (low 16 bits) and
; X (high 16 bits). Both must survive: the compiler keeps relying on
; the upstream "primary not changed, Z flag will be set" contract.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __tst32

        .segment "CODE"

__tst32:
        cmp     #$0000          ; Z = (A == 0), N/V trashed but unused
        bne     @LRet
        cpx     #$0000          ; Z = (X == 0): whole value is zero
@LRet:  rts                     ; A and X untouched
