;
; strcmp.s - string compare for the ucgs target (remediation 2.6).
;
; int __fastcall__ strcmp (const char* a, const char* b): b arrives in A
; (address) and X (bank); a is the most recently pushed slot at [SSP].
; The return is a 32-bit int: the sign of the difference of the first
; differing high-order-plain byte pair, normalised to -1, 0 or +1 as the
; remediation doc prescribes.  Both strings are walked by one shared
; 16-bit index Y through two cells ($DD..$DF for a, $D8..$DA for b), and
; every compare stays in 8-bit mode, so the stale high half of a byte
; load never reaches a decision.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _strcmp

        .segment "CODE"

_strcmp:
        sta     $D8                     ; b cell: word from A...
        sep     #$20
        .a8
        stx     $DA                     ; ...bank from X7..0
        ldy     #$0000
        lda     [$E4],y
        sta     $DD                     ; a cell word low (slot at [SSP])
        ldy     #$0001
        lda     [$E4],y
        sta     $DE                     ; a cell word high: the walk is
                                        ; in .a8 here, so the byte store
                                        ; above touches $DD only and the
                                        ; high byte would stay DP garbage
                                        ; with one load
        ldy     #$0002
        lda     [$E4],y
        sta     $DF                     ; a bank
        .a16
        rep     #$20
        ldy     #$0000
@Lloop:
        sep     #$20
        .a8
        lda     [$DD],y                 ; byte of a
        tax
        lda     [$D8],y                 ; byte of b
        bne     @LbNonzero
        txa                             ; b ended: equal only if a ended too
        beq     @Lzero
        bra     @Lpos
@LbNonzero:
        cpx     #$00
        beq     @Lneg                   ; a ended first: a < b
        txa
        sec
        sbc     [$D8],y                 ; a - b, byte signed
        beq     @Lnext                  ; bytes equal: walk on
        bcs     @Lpos                   ; no borrow: a > b
@Lneg:
        .a16
        rep     #$20
        lda     #$FFFF
        ldx     #$FFFF                  ; int32 -1
        rts
@Lpos:
        .a16
        rep     #$20
        lda     #$0001
        ldx     #$0000
        rts
@Lzero:
        .a16
        rep     #$20
        lda     #$0000
        ldx     #$0000
        rts
@Lnext:
        iny                             ; 16-bit index (X flag sizes it)
        bra     @Lloop
