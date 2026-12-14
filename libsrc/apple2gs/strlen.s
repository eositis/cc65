;
; strlen.s - string length for the apple2gs target (remediation 2.6).
;
; size_t __fastcall__ strlen (const char* s): the 16-bit address arrives
; in A (DBR = 0 fixes the walk to bank $00).  The scan indexes Y through
; the cell at $DC/$DD; the width of each load follows the M flag, so the
; byte test is a true byte test, and Y stays 16-bit (X flag) for strings
; longer than a page.  A byte load leaves A15..8 stale, but only the zero
; test consumes it, so no mask is needed; the result comes from TAY and
; is therefore a clean 16-bit count.  size_t on this target is 16-bit,
; so A alone carries the return value.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _strlen

        .segment "CODE"

_strlen:
        sta     $DC                     ; walk cell = string address
        ldy     #$0000
@Lloop:
        sep     #$20
        .a8
        lda     ($DC),y                 ; byte, zero terminates
        beq     @Ldone
        .a16
        rep     #$20
        iny
        bra     @Lloop
@Ldone:
        .a16
        rep     #$20
        tya                             ; length = index of the NUL byte
        rts
