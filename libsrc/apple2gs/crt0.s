;
; crt0.s — startup module for the apple2gs target of the 65816 fork.
;
; Brings the machine up in native mode exactly like the Merlin phase 1
; programs do (see uC-GS/src/asm/hello.s): 16 bit registers, direct page
; $0000, data bank $00, the hardware stack on the whole $1000-$1FFF
; window with S = $1FFF, and 2.8 MHz through the shared speed helper
; (speed.s), which also records the speed byte at $03E4 for the
; harnesses.  The speed bit is read and written at $E0C036 because a
; previous program may have shadowed the bank 0 soft switches through
; $C035 bit 6, and $E0/$E1 always see the Mega II registers directly.
;
; The 4 KB stack keeps C frames inside $1000-$1FFF: a deep call chain
; can never walk down into page $00, where the runtime library keeps
; its scratch (mul16, div16, ...).  The one page stack this replaces
; ($01FF) let exactly that happen — remediation finding 2.1.
;
; The BSS image is cleared a byte at a time before main runs, so a
; program re-run in place over a dirty image never inherits stale
; data.  After main returns, store $A5 at the DONE mailbox $03F0 and
; spin; a nonzero return is parked at $03F2 and $EE marks the mailbox.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __STARTUP__ : absolute = 1      ; Mark as entry

        .import         _main
        .import         _speed_fast
        .import         __BSS_RUN__, __BSS_SIZE__


; ------------------------------------------------------------------
; Data page scratch map, direct page $0000 (see D = 0 below). The code
; generator emits these addresses literally; no symbols cross module
; boundaries, so crt0 is the only place the map is written down:
;
;   $C0..$DF  runtime library scratch (mul16, mul32, div16, div32);
;             the routines are leaves, so no nesting to worry about
;   $E0/$E1   indirect call target (g_callind -> __callind)
;   $E2..$E9  g_swap staging (four words), also the pair saved by
;             g_save/g_restore around calls that cross an expression
;
; Nothing else in the target may use $C0..$EF in stage A: C objects
; live in DATA/BSS above $2000 and the linker configuration defines no
; zeropage segment, so these bytes belong to the compiler and to the
; runtime routines alone, each in its own half.  With S = $1FFF the
; hardware stack never reaches page $00, so a C frame can never share
; a byte with this map.
; ------------------------------------------------------------------


; ------------------------------------------------------------------

        .segment "STARTUP"

Start:
        sei                     ; No interrupts while we set up
        clc
        xce                     ; Native mode

        rep     #$30            ; 16 bit A and X

        lda     #$1FFF
        tcs                     ; S = $1FFF: the hardware stack owns the
                                ; whole $1000-$1FFF window, so C frames
                                ; grow away from the $00xx scratch

        lda     #$0000
        tcd                     ; Direct page = $0000
        xba                     ; Data bank = $00 (stack neutral: pha in
                                ; A16 pushes two bytes but plb pulls one)

        jsr     _speed_fast     ; 2.8 MHz; the helper also stores the
                                ; speed byte at $03E4 for the harnesses

        ; Clear BSS a byte at a time.  Index registers stay 16 bit so a
        ; block larger than one page still clears.  SEP #$20 sets the M
        ; flag only — X and Y keep their 16 bit width — which is the
        ; same flag state _speed_fast leaves behind, so the two blocks
        ; share one sep/rep pair around the whole sequence.
        sep     #$20
        .a8
        ldy     #__BSS_SIZE__
        beq     BssDone
        ldx     #$0000
        lda     #$00
BssLoop:
        sta     __BSS_RUN__,x
        inx
        dey
        bne     BssLoop
BssDone:
        rep     #$20
        .a16

        jsr     _main           ; int main (void); return value checked

        sta     $03F2           ; failure id (low byte), parked above DONE
        cmp     #$0000          ; so the 16 bit DONE store cannot erase it
        bne     Failed          ; (sta does not set flags: test explicitly)
        lda     #$00A5
        sta     $03F0           ; DONE mailbox: success
        bra     Forever

Failed:
        lda     #$00EE
        sta     $03F0           ; DONE mailbox: main returned nonzero

Forever:
        bra     Forever         ; Park the CPU
