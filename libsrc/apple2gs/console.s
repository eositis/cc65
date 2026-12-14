;
; console.s - 40x3 text console for the apple2gs target (remediation 2.6).
;
; Same geometry as the ucgs console: rows at $0400, $0480 and $0500 of
; bank $00 (where the IIgs text screen boots), 40 cells per row, stride
; $80, high-bit ASCII, blank $A0.  The cursor is two bytes in BSS (__cx
; then __cy): the startup BSS clear guarantees column 0, row 0, and
; DBR = 0 lets absolute addressing reach it without a cell.  Writes wrap
; at column 40 onto the next row and keep overwriting the last row -
; Stage A does not scroll.  Characters below $20 are dropped except $0A
; (newline) and $0D (carriage return).
;
; Calling convention (the generated-code contract, proven by the f2 and
; arith oracle corpus): the last argument arrives in A (16-bit here),
; earlier arguments sit at $03,s, $05,s, ... above the two-byte JSR
; return, and the caller pops them.  A callee must read its $03,s slots
; before any PHA or JSR shifts the stack window; only _cputc parks a word
; on the stack and it reads no arguments.
;
; Byte loads with M = 1 leave A15..8 stale; each load that feeds 16-bit
; arithmetic is masked with AND #$00FF after REP #$20 (the documented
; widening mask).  Walks use the near direct-indirect form ($dc),Y
; ($B1/$91/$F1): DBR = 0 fixes them to bank $00, where this target lives.
; Cell claims, see asminc/apple2gs.inc: $DC/$DD = walk cell (cputc and
; the string leaves), $DA/$DB = second walk cell (cputs only, disjoint
; from cputc, which it nests), $D7 = fill byte scratch (memset, a leaf).
; None of them is a compiler slot ($E0..$EF stay alone).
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
__cy := __cx + 1                ; layout contract: the two bytes are adjacent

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
        ora     #$00C0                  ; the text page wants high-bit ASCII
        tax                             ; stash; the M = 1 store uses X7..0

        ; video address = $0400 + (row << 7) + column, staged into $DC/$DD
        sep     #$20
        .a8
        lda     __cy                    ; row byte (A15..8 stays stale here)
        .a16
        rep     #$20
        and     #$00FF                  ; the documented widening mask
        asl     a                       ; row * 128 (row <= 2)
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        asl     a
        clc
        adc     #$0400
        pha                             ; park the row base (balanced by PLA;
                                        ; cputc reads no $03,s arguments)
        sep     #$20
        .a8
        lda     __cx                    ; column byte
        .a16
        rep     #$20
        and     #$00FF
        clc
        adc     $01,s                   ; stack-relative top = the parked base
        sta     $DC                     ; walk cell = video address
        pla                             ; (pops into A, discarded)
        sep     #$20
        .a8
        ldy     #$0000
        txa                             ; character; the store uses AL only
        sta     ($DC),y                 ; the character hits the screen

        ; Advance the cursor - three short byte steps in 8-bit mode.
        lda     __cx
        clc
        adc     #$01
        cmp     #$28                    ; 40 columns per row
        bne     @LsaveCx
        lda     #$00
@LsaveCx:
        sta     __cx
        bne     @LRet                   ; STA sets no flags: Z is still the
                                        ; CMP above, so a new nonzero column
                                        ; skips the row bump
        lda     __cy
        clc
        adc     #$01
        cmp     #$03
        bcc     @LsaveCy
        lda     #$02                    ; clamp: no scroll past the last row
@LsaveCy:
        sta     __cy
@LRet:
        .a16
        rep     #$20
        rts

@LNewline:
        sep     #$20
        .a8
        lda     #$00
        sta     __cx                    ; column 0
        lda     __cy
        clc
        adc     #$01
        cmp     #$03
        bcc     @LnlSave
        lda     #$02
@LnlSave:
        sta     __cy
        .a16
        rep     #$20
        rts

@LReturn:
        sep     #$20
        .a8
        lda     #$00
        sta     __cx                    ; column 0, row untouched
        .a16
        rep     #$20
        rts

@LDrop:
        rts                             ; control codes other than NL/CR

; -----------------------------------------------------------------------
; void __fastcall__ cputs (const char* s) - A = address
; -----------------------------------------------------------------------
_cputs:
        sta     $DA                     ; second walk cell (cputs' own)
@Lloop:
        sep     #$20
        .a8
        ldy     #$0000
        lda     ($DA),y
        beq     @Ldone
        .a16
        rep     #$20
        jsr     _cputc                  ; nests cputc: $DA..$DB stay intact
        sep     #$20
        .a8
        inc     $DA                     ; walk: 8-bit steps, carry into the
        bne     @Lnext                  ; cell's high byte
        inc     $DB
@Lnext:
        bra     @Lloop
@Ldone:
        .a16
        rep     #$20
        rts

; -----------------------------------------------------------------------
; void __fastcall__ gotoxy (unsigned char x, unsigned char y)
; A = y (last argument); x at $03,s, read before any stack change
; -----------------------------------------------------------------------
_gotoxy:
        tax                             ; y to X; A becomes free
        lda     $03,s                   ; slot word = x
        sep     #$20
        .a8
        sta     __cx
        txa
        sta     __cy
        .a16
        rep     #$20
        rts

; -----------------------------------------------------------------------
; void clrscr (void) - plain cdecl, no arguments
; -----------------------------------------------------------------------
_clrscr:
        lda     #$0400
        sta     $DC
        sep     #$20
        .a8
        ldy     #$0000
        ldx     #$28                    ; 40 columns; X16 keeps DEX 16 bit
        lda     #$A0                    ; blank cell
@Lfill0:
        sta     ($DC),y
        inc     $DC
        dex
        bne     @Lfill0
        .a16
        rep     #$20
        lda     #$0480
        sta     $DC
        sep     #$20
        .a8
        ldx     #$28
        lda     #$A0
@Lfill1:
        sta     ($DC),y
        inc     $DC
        dex
        bne     @Lfill1
        .a16
        rep     #$20
        lda     #$0500
        sta     $DC
        sep     #$20
        .a8
        ldx     #$28
        lda     #$A0
@Lfill2:
        sta     ($DC),y
        inc     $DC
        dex
        bne     @Lfill2
        lda     #$00
        sta     __cx                    ; cursor home
        sta     __cy
        .a16
        rep     #$20
        rts
