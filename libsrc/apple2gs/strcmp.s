;
; strcmp.s - string compare for the apple2gs target (remediation 2.6).
;
; int __fastcall__ strcmp (const char* a, const char* b): b arrives in A,
; a sits at $03,s (pushed first and only, so the single slot is the one
; nearest the return address).  Both cells are staged at entry, before
; any stack change.  The return is the sign of the difference of the
; first differing byte pair, normalised to -1, 0 or +1 as the remediation
; doc prescribes; int on this target is 16-bit, so A alone carries it.
; Every compare stays in 8-bit mode (the SBC operand is the near
; direct-indirect form, width follows M), so stale high halves from byte
; loads never reach a decision.  Cells: a at $DC/$DD, b at $DA/$DB.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _strcmp

        .segment "CODE"

_strcmp:
        sta     $DA                     ; b cell from A
        lda     $03,s
        sta     $DC                     ; a cell from the slot
        ldy     #$0000
@Lloop:
        sep     #$20
        .a8
        lda     ($DC),y                 ; byte of a
        tax
        lda     ($DA),y                 ; byte of b
        bne     @LbNonzero
        txa                             ; b ended: equal only if a ended too
        beq     @Lzero
        bra     @Lpos
@LbNonzero:
        cpx     #$00
        beq     @Lneg                   ; a ended first: a < b
        txa
        sec
        sbc     ($DA),y                 ; a - b, byte signed
        beq     @Lnext                  ; bytes equal: walk on
        bcs     @Lpos                   ; no borrow: a > b
@Lneg:
        .a16
        rep     #$20
        lda     #$FFFF                  ; int16 -1
        rts
@Lpos:
        .a16
        rep     #$20
        lda     #$0001
        rts
@Lzero:
        .a16
        rep     #$20
        lda     #$0000
        rts
@Lnext:
        iny                             ; 16-bit index (X flag sizes it)
        bra     @Lloop
