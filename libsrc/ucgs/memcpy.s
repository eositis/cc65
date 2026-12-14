;
; memcpy.s - byte block copy for the ucgs target (remediation 2.6).
;
; void* __fastcall__ memcpy (void* d, const void* s, size_t n): the count
; arrives in A (low 16) and X (high 16), dest and src are 4-byte slots on
; the software stack (src most recently pushed at [SSP], dest at [SSP+4],
; each low word at +0/+1 and bank/high word at +2/+3).  The function
; returns d in A:X by re-reading the dest slot - the callee never moves
; the SSP cell, so the slots are still intact at the exit.
;
; Stage A limits, documented: the count is used as its low 16 bits (a
; count whose high half is nonzero copies only the low part); the copy is
; byte-wise ascending, so overlapping regions behave like a forward memmove;
; walks index Y (16 bit), so a block must not cross a 64K bank boundary
; from its start.  The cells $DD..$DF (dest) and $D8..$DA (src) follow the
; scratch claim in asminc/ucgs.inc; memcpy is a leaf, so the div/mul
; scratch cannot live in those bytes at the same time.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _memcpy

        .segment "CODE"

_memcpy:
        tax                             ; count (low 16) to X; sets Z
        beq     @Lret                   ; zero count: nothing to copy
        ldy     #$0004
        lda     [$E4],y
        sta     $DD                     ; dest cell word
        sep     #$20
        .a8
        ldy     #$0006
        lda     [$E4],y
        sta     $DF                     ; dest bank
        .a16
        rep     #$20
        ldy     #$0000
        lda     [$E4],y
        sta     $D8                     ; source cell word
        sep     #$20
        .a8
        ldy     #$0002
        lda     [$E4],y
        sta     $DA                     ; source bank
        ldy     #$0000                  ; walk index starts at the cell base
@Lloop:
        lda     [$D8],y                 ; byte loads: M = 1 keeps A15..8
        sta     [$DD],y                 ; stale, but a store uses AL only
        iny
        dex                             ; X16: DEX steps the full 16-bit count
        bne     @Lloop
        .a16
        rep     #$20
        ldy     #$0006
        lda     [$E4],y
        tax                             ; return d: high word re-read from
        ldy     #$0004                  ; the still-intact slot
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
