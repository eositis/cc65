;
; strlen.s - string length for the ucgs target (remediation 2.6).
;
; size_t __fastcall__ strlen (const char* s) - the pointer arrives in A
; (address) and X (bank); the result is a 32-bit size_t in A (low 16) and
; X (high 16, always 0 here).  The scan walks Y (16-bit) through the
; 3-byte cell at $DD/$DE/$DF, so the string may live in any bank.  A byte
; load with M = 1 leaves A15..8 stale, but every consumer below compares
; or stores bytes only, so no mask is needed until the final TAY hands the
; count over as a clean 16-bit value.  The cell stays in place; Y is the
; index, which keeps the bank byte fixed for scans longer than a page.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _strlen

        .segment "CODE"

_strlen:
        sta     $DD                     ; string cell: word from A...
        sep     #$20
        .a8
        stx     $DF                     ; ...bank from X7..0
        .a16
        rep     #$20
        ldy     #$0000
@Lloop:
        sep     #$20
        .a8
        lda     [$DD],y                 ; byte, zero terminates
        beq     @Ldone
        .a16
        rep     #$20
        iny
        bra     @Lloop
@Ldone:
        .a16
        rep     #$20
        tya                             ; length = index of the NUL byte
        ldx     #$0000                  ; size_t high half
        rts
