;
; callind.s — indirect call trampoline for the apple2gs target.
;
; g_callind stores the 16 bit target address into direct page $E0/$E1,
; then reaches here with jsr. The hardware stack therefore holds the
; same two byte return address a direct jsr would have left, and the
; callee finishes with an ordinary rts. The target runs in the current
; bank (bank $00 in stage A); a 65816 jsr never pushes a bank byte.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __callind

        .segment "CODE"

__callind:
        jmp     ($00E0)         ; 16 bit indirect through the data page
                                ; word; execution stays in the current
                                ; bank (op $6C, no bank byte involved).
