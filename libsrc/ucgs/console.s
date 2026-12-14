;
; console.s - 40x3 text console for the ucgs target (remediation 2.6).
;
; Text page: three rows of 40 high-bit-ASCII cells at $00:$0400, $00:$0480
; and $00:$0500 (the GSSquared native boot screen lives in bank $00, which
; is why the video cell carries bank $00 while statics live in bank $02).
; The cursor is two bytes in BSS (__cx, then __cy - one 3-byte cell reaches
; both), so the startup BSS clear guarantees column 0, row 0 on entry; the
; data-page bytes $C0..$DF hold no persistent state because the loader
; leaves them undefined.
;
; Calling convention (the generated-code contract, runtime-proven):
;   __fastcall__: last argument arrives in A (low 16 bits) and X (high 16
;   bits, the bank byte of a pointer in its low half); every earlier
;   argument is a 4-byte slot on the software stack, slot j at [SSP + 4*j]
;   counting from the most recently pushed, low word at +0/+1 and high
;   word at +2/+3.  The SSP itself is the 3-byte cell at $E4/$E5/$E6, so
;   LDA [$E4],Y reads slot bytes directly (Y = slot offset, 16 bit).
;   The caller pops the slots; a callee never moves the SSP cell.
;
; Two runtime rules from the cell probe (see remediation doc):
;   - A byte load with M = 1 leaves A15..8 unchanged.  Every byte loaded
;     with M = 1 and then widened into 16-bit arithmetic is masked with
;     AND #$00FF first; pure 8-bit compares and stores need no mask.
;   - Walks use the direct-indirect-LONG forms LDA [$dd],Y / STA [$dd],Y
;     ($B7/$97): the 3-byte cell is the full 24-bit target, the width
;     follows the M flag, and the near form ($dd),Y is DBR-relative, so
;     it can never reach a static and must not be used here.
;
; Scratch claim (documented in asminc/ucgs.inc): the video cell at
; $DD/$DE/$DF, the string cell at $D8/$D9/$DA (cputs only) and the row
; base word at $D4/$D5.  None of these is a compiler slot ($E0..$EF stay
; alone) and no console entry ever calls a runtime routine, so the div/mul
; scratch lives in those bytes at different times, never during a call.
; cputs nests cputc and keeps only its own cell ($D8..$DA); cputc touches
; $DD..$DF and $D4/$D5 and never reads $D8..$DA, so the nesting is safe.
;
; Geometry: writes wrap at column 40 to column 0 of the next row; after
; the last row (index 2) the cursor stays there and keeps overwriting -
; Stage A does not scroll.  gotoxy stores the coordinates without
; validation; callers stay inside the 40x3 window.  Characters below
; $20 are dropped except $0A (newline) and $0D (carriage return).
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         _cputc
        .export         _cputs
        .export         _gotoxy
        .export         _clrscr

        .segment "BSS"

__cx:   .res    2               ; byte 0 = column, byte 1 = row
__cy := __cx + 1                ; layout contract: one cell covers both

        .segment "CODE"

; -----------------------------------------------------------------------
; void __fastcall__ cputc (char c) - A = character
; -----------------------------------------------------------------------
_cputc:
        and     #$00FF                  ; character = low byte; keep A clean
        cmp     #$000A
        beq     @LNewline
        cmp     #$000D
        beq     @LReturn
        cmp     #$0020
        bcc     @LDrop
        jmp     @LPrint                 ; the helper blocks sit below and
                                        ; are in range; the print body is
                                        ; too far for a rel8 branch, so
                                        ; control transfers by absolute jmp
@LNewline:
        lda     #__cx
        sta     $DD
        sep     #$20
        .a8
        lda     #$02
        sta     $DF
        ldy     #$0000
        lda     #$00
        sta     [$DD],y                 ; column 0
        ldy     #$0001
        lda     [$DD],y
        clc
        adc     #$01
        cmp     #$03
        bcc     @LnlSave
        lda     #$02
@LnlSave:
        sta     [$DD],y
        .a16
        rep     #$20
        rts

@LReturn:
        lda     #__cx
        sta     $DD
        sep     #$20
        .a8
        lda     #$02
        sta     $DF
        ldy     #$0000
        lda     #$00
        sta     [$DD],y                 ; column 0, row untouched
        .a16
        rep     #$20
        rts

@LDrop:
        .a16
        rep     #$20
        rts                             ; control codes other than NL/CR

@LPrint:
        ora     #$00C0                  ; the text page wants high-bit ASCII
        tax                             ; stash; a M=1 store uses X7..0 only

        ; Cursor cell -> __cx; row base = $0400 + (row << 7)
        lda     #__cx
        sta     $DD
        sep     #$20
        .a8
        lda     #$02                    ; static bank, where BSS lives
        sta     $DF
        ldy     #$0001
        lda     [$DD],y                 ; row byte (8-bit load leaves A15..8
                                        ; at its OLD value: mask only after
                                        ; widening, never before)
        .a16
        rep     #$20
        and     #$00FF
        asl     a                       ; row * 128 (value <= 256, fits)
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        clc
        adc     #$0400
        sta     $D4                     ; row base word ($D4/$D5)
        sep     #$20
        .a8
        ldy     #$0000
        lda     [$DD],y                 ; column byte, same widen-first rule
        .a16
        rep     #$20
        and     #$00FF
        clc
        adc     $D4
        sta     $DD                     ; video cell word
        sep     #$20
        .a8
        lda     #$00                    ; the video page lives in bank $00
        sta     $DF
        txa
        ldy     #$0000
        sta     [$DD],y                 ; the character hits the screen

        ; Advance the cursor: re-stage the __cx cell, walk it in 8 bit.
        ; The cell address is a 16-bit immediate, so the staging
        ; sequence briefly widens A back to 16 bit and returns to 8.
        rep     #$20
        .a16
        lda     #__cx
        sta     $DD
        sep     #$20
        .a8
        lda     #$02
        sta     $DF
        ldy     #$0000
        lda     [$DD],y
        clc
        adc     #$01
        cmp     #$28                    ; 40 columns per row
        bne     @LsaveCx
        lda     #$00
@LsaveCx:
        sta     [$DD],y
        bne     @LRet                   ; STA sets no flags: Z is still the
                                        ; CMP #$28 above, so a nonzero new
                                        ; column skips the row bump
        ldy     #$0001
        lda     [$DD],y
        clc
        adc     #$01
        cmp     #$03
        bcc     @LsaveCy
        lda     #$02                    ; clamp: no scroll past the last row
@LsaveCy:
        sta     [$DD],y
@LRet:
        .a16
        rep     #$20
        rts

; -----------------------------------------------------------------------
; void __fastcall__ cputs (const char* s) - A = address, X = bank
; -----------------------------------------------------------------------
_cputs:
        sta     $D8                     ; string cell: word from A...
        sep     #$20
        .a8
        stx     $DA                     ; ...bank from X7..0
        .a16
        rep     #$20
@Lloop:
        sep     #$20
        .a8
        ldy     #$0000
        lda     [$D8],y
        beq     @Ldone
        .a16
        rep     #$20
        jsr     _cputc                  ; nests cputc; only $D8..$DA matter
        sep     #$20
        .a8
        inc     $D8                     ; walk: 8-bit cell steps, carry into
        bne     @Lnext                  ; the high byte (bank stays put)
        inc     $D9
@Lnext:
        bra     @Lloop
@Ldone:
        .a16
        rep     #$20
        rts

; -----------------------------------------------------------------------
; void __fastcall__ gotoxy (unsigned char x, unsigned char y)
; A = y (last argument), x in the first slot at [SSP]
; -----------------------------------------------------------------------
_gotoxy:
        tax                             ; y to X; A now free for the slot
        ldy     #$0000
        lda     [$E4],y                 ; slot word = x
        tay                             ; carry x in Y (16 bit at entry);
                                        ; no pha/pla: their width follows the
                                        ; M flag, and this routine crosses
                                        ; widths, so mixed phases would skew
                                        ; the hardware stack
        lda     #__cx
        sta     $DD                     ; cursor CELL (the __cx address),
                                        ; not a value
        sep     #$20
        .a8
        lda     #$02
        sta     $DF                     ; static bank
        tya
        ldy     #$0000
        sta     [$DD],y                 ; column = x
        txa
        ldy     #$0001
        sta     [$DD],y                 ; row = y
        .a16
        rep     #$20
        rts

; -----------------------------------------------------------------------
; void clrscr (void) - plain cdecl, no arguments
; -----------------------------------------------------------------------
_clrscr:
        lda     #$0400
        sta     $DD
        sep     #$20
        .a8
        lda     #$00                    ; video page in bank $00
        sta     $DF
        ldx     #$0028
        ldy     #$0000
        lda     #$A0                    ; blank cell
@Lfill0:
        sta     [$DD],y
        inc     $DD
        dex
        bne     @Lfill0
        rep     #$20
        .a16
        lda     #$0480
        sta     $DD
        sep     #$20
        .a8
        ldx     #$0028
        lda     #$A0
@Lfill1:
        sta     [$DD],y
        inc     $DD
        dex
        bne     @Lfill1
        rep     #$20
        .a16
        lda     #$0500
        sta     $DD
        sep     #$20
        .a8
        ldx     #$0028
        lda     #$A0
@Lfill2:
        sta     [$DD],y
        inc     $DD
        dex
        bne     @Lfill2

        ; Cursor back to the origin: re-stage the __cx cell.  The fill
        ; loop left A at 8 bit, so widen again for the 16-bit immediate.
        rep     #$20
        .a16
        lda     #__cx
        sta     $DD
        sep     #$20
        .a8
        lda     #$02
        sta     $DF
        ldy     #$0000
        lda     #$00
        sta     [$DD],y
        ldy     #$0001
        sta     [$DD],y
        .a16
        rep     #$20
        rts
