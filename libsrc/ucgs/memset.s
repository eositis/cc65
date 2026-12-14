;
; memset.s - byte block fill for the ucgs target (remediation 2.6).
;
; void* __fastcall__ memset (void* s, int c, size_t n): the count arrives
; in A (low 16, high half ignored exactly as in memcpy), value and pointer
; are slots (value most recently pushed at [SSP], pointer at [SSP+4]).
; The fill byte is the low byte of c at [SSP+0]; it is parked at $D7, the
; one free byte above the mul32 scratch set - memset is a leaf, so no
; runtime routine can be using it during the call.  Returns s in A:X by
; re-reading the pointer slot.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _memset

        .segment "CODE"

_memset:
        tax                             ; count (low 16) to X; sets Z
        beq     @Lret
        ldy     #$0004
        lda     [$E4],y
        sta     $DD                     ; target cell word
        sep     #$20
        .a8
        ldy     #$0006
        lda     [$E4],y
        sta     $DF                     ; target bank
        ldy     #$0000
        lda     [$E4],y                 ; low byte of the value slot
        sta     $D7                     ; fill byte scratch
        ldy     #$0000                  ; walk index starts at the cell base
@Lloop:
        lda     $D7
        sta     [$DD],y
        iny
        dex                             ; 16-bit count step (X16)
        bne     @Lloop
        .a16
        rep     #$20
        ldy     #$0006
        lda     [$E4],y
        tax                             ; return s from the slot
        ldy     #$0004
        lda     [$E4],y
        rts

@Lret:
        .a16
        rep     #$20
        ldy     #$0006
        lda     [$E4],y
        tax
        ldy     #$0004
        lda     [$E4],y
        rts
