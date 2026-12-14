;
; memcpy.s - byte block copy for the apple2gs target (remediation 2.6).
;
; void* __fastcall__ memcpy (void* d, const void* s, size_t n): the count
; arrives in A; d and s sit at $03,s and $05,s above the return address
; (s most recently pushed, so s = $03,s and d = $05,s).  The slots are
; read into cells at function entry, before any stack change, and the
; return value re-reads d from $05,s - the callee never pops, so the slot
; is still there at the exit.
;
; Stage A limits, documented: the copy is byte-wise ascending (overlap
; behaves like a forward memmove); Y is 16-bit, so a block must not cross
; a 64K boundary from its start; the count arrives as a 16-bit size_t.
; Cells: dest at $DC/$DD, source at $DA/$DB (see asminc/apple2gs.inc);
; memcpy is a leaf, so the div/mul scratch cannot overlap the claim.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _memcpy

        .segment "CODE"

_memcpy:
        tax                             ; count to X (16-bit); sets Z
        beq     @Lret
        lda     $03,s
        sta     $DA                     ; source cell
        lda     $05,s
        sta     $DC                     ; dest cell
        ldy     #$0000                  ; walk index starts at the cell base
@Lloop:
        sep     #$20
        .a8
        lda     ($DA),y                 ; byte loads: M = 1 keeps A15..8
        sta     ($DC),y                 ; stale, but a store uses AL only
        iny
        dex                             ; X16: DEX steps the full count
        bne     @Lloop
        .a16
        rep     #$20
@Lret:
        lda     $05,s                   ; return d: slot still intact
        rts
