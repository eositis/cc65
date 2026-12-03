;
; crt0.s — startup module for the apple2gs target of the 65816 fork.
;
; Brings the machine up in native mode exactly like the Merlin phase 1
; programs do (see uC-GS/src/asm/hello.s): 16 bit registers, direct page
; $0000, data bank $00, hardware stack in page $01 with S = $01FF, and
; 2.8 MHz. The speed bit is read and written at $E0C036 because a
; previous program may have shadowed the bank 0 soft switches through
; $C035 bit 6, and $E0/$E1 always see the Mega II registers directly.
;
; After main returns, store $A5 at the DONE mailbox $03F0 and spin.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __STARTUP__ : absolute = 1      ; Mark as entry

        .import         _main


; ------------------------------------------------------------------
; Data page scratch map, direct page $0000 (see D = 0 below). The code
; generator emits these addresses literally; no symbols cross module
; boundaries, so crt0 is the only place the map is written down:
;
;   $E0/$E1   indirect call target (g_callind -> __callind)
;   $E2..$E9  g_swap staging (four words)
;
; Nothing else in the target may use $E0..$E9 in stage A.
; ------------------------------------------------------------------


; ------------------------------------------------------------------

        .segment "STARTUP"

Start:
        sei                     ; No interrupts while we set up
        clc
        xce                     ; Native mode

        rep     #$30            ; 16 bit A and X

        lda     #$01FF
        tcs                     ; S = $01FF, stack page $01

        lda     #$0000
        tcd                     ; Direct page = $0000
        pha
        plb                     ; Data bank = $00

        ; 2.8 MHz: CYAREG ($C036) bit 7 set, through the $E0 shadow
        ; view so a shadowed $C036 cannot hide the register. 8 bit
        ; accesses because the soft switch takes one byte.

        sep     #$30
        lda     $E0C036         ; ldal: 24 bit addressing, 8 bit load
        ora     #$80
        sta     $E0C036         ; stal: 24 bit addressing, 8 bit store
        rep     #$30

        jsr     _main           ; int main (void); return value checked

        sta     $03F2           ; failure id (low byte), parked above DONE
        bne     Failed          ; so the 16 bit DONE store cannot erase it
        lda     #$00A5
        sta     $03F0           ; DONE mailbox: success
        bra     Forever

Failed:
        lda     #$00EE
        sta     $03F0           ; DONE mailbox: main returned nonzero

Forever:
        bra     Forever         ; Park the CPU
