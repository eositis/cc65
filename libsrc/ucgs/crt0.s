;
; crt0.s — startup module for the ucgs target of the 65816 fork.
;
; Entry contract (docs/architecture.md, frozen ABI): the phase-1 loader
; jumps here with jml $028000 after reading the image into bank $02. The
; CPU state on arrival is: native, PB=$02, DB=$00, D=$0000, S=$01FF,
; 16 bit registers, 2.8 MHz. The image never executes XCE, so there is
; nothing here except seeding the software stack pointer and the
; UCGS_ADRBANK cell.
;
; The stack pointer is the 24-bit little-endian cell $E4/$E5/$E6 in the
; bank $00 direct page (D is 0, so these are absolute zero page). It
; points into expansion RAM and grows down; $031000 is the base the
; Merlin reference programs use (src/asm/leaf.s callstk seeds the same
; value).
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __STARTUP__ : absolute = 1      ; Mark as entry

        .import         _main


        .segment "STARTUP"

Start:
        ; Seed the software stack: SSP = $031000, in bank 0 direct page.
        ; 16 bit stores put the low halves; $E6 gets the bank byte.
        lda     #$1000
        sta     $00E4
        lda     #$0003
        sta     $00E6

        ; Seed the address bank: UCGS_ADRBANK cell $FC = $02, the bank
        ; the image was loaded into.  Generated address materializers
        ; load the bank from this cell (patch 11) instead of a literal,
        ; so the same image would run in any bank a loader plants it in.
        lda     #$0002
        sta     $00FC

        jsr     _main           ; int main (void); same bank, RTS return

        ; Freestanding park. The ucgs program signals completion itself
        ; (acceptance contract: store $A5 at the $03F0 mailbox); we never
        ; return to the loader, which has left no return address anywhere.
        sec                     ; C dead after main returns
Forever:
        bcs     Forever           ; always-taken park, no BRA
