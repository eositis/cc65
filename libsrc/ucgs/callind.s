;
; callind.s — indirect call trampoline for the ucgs target.
;
; The frozen ABI makes $E0/$E1/$E2 the 24-bit pointer cell of direct
; page (docs/architecture.md: "$E0 is a 3-byte pointer"). g_callind for
; ucgs stages the full 24-bit target there, and this trampoline jumps
; through it with the 65816 direct-indirect-long form (opcode $DC): the
; three bytes at $00E0 are the target address, no bank byte is involved
; in the operand, and the jump reaches any bank. A call staged this way
; carries the return address on the hardware stack exactly like jsr, so
; the callee ends with RTS (same bank) or RTL (bank crossing is the
; caller's problem, not the callee's: RTL pulls a 3-byte return when
; the call came in through JSL, which this is not — all indirect C
; calls in a bank-$02 program are same-bank and end in RTS).
;
; (The 2-byte staging arm in g_callind is replaced on the ucgs path in
; the same change series that converts frames to the software stack.)
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __callind

        .segment "CODE"

__callind:
        jmp     [$00E0]         ; 24-bit indirect through the pointer
                                ; cell; may change PB (op $DC reads a
                                ; 3-byte address from direct page).
