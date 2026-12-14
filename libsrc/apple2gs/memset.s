;
; memset.s - byte block fill for the apple2gs target (remediation 2.6).
;
; void* __fastcall__ memset (void* s, int c, size_t n): the count arrives
; in A; c sits at $03,s and the pointer at $05,s (pointer pushed first).
; The fill byte is the low byte of c read stack-relative in 8-bit mode
; (the operand is the stack offset, the load width follows M); it is
; parked at $D7, a byte no runtime routine claims (see the scratch note
; in asminc/apple2gs.inc).  Returns s by re-reading the $05,s slot.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _memset

        .segment "CODE"

_memset:
        tax                             ; count to X (16-bit); sets Z
        beq     @Lret
        sep     #$20
        .a8
        lda     $03,s                   ; low byte of the value slot
        sta     $D7                     ; fill byte scratch
        .a16
        rep     #$20
        lda     $05,s
        sta     $DC                     ; target cell
        ldy     #$0000                  ; walk index starts at the cell base
@Lloop:
        sep     #$20
        .a8
        lda     $D7
        sta     ($DC),y
        iny
        dex                             ; X16: 16-bit count step
        bne     @Lloop
        .a16
        rep     #$20
@Lret:
        lda     $05,s                   ; return s: slot still intact
        rts
