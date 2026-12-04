;
; mul32.s — 32 bit multiply for the apple2gs target.
;
; g_mul calls this with the right hand side long in A (low word) and X
; (high word) and the left hand side long on the stack. With the return
; address of the subroutine on top, the left hand side low word is at
; $3,s and its high word at $5,s. The low word of the product only
; depends on the low operand bits, so signed and unsigned operands use
; this one routine. The result comes back in A (low) and X (high); the
; caller cleans the left hand side off the stack (ply, ply) itself.
;
; Scratch follows the runtime window of the data page map in crt0.s:
; $C0..$DF belong to the runtime library, $E0..$EF to the compiler. The
; routines below never touch the compiler window, so a library call can
; not clobber a saved primary register (g_save) or swap staging.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __mul32

        .segment "CODE"

__mul32:
        sta     $00C0           ; rhs low word
        stx     $00C2           ; rhs high word
        lda     $3,s            ; lhs low word
        sta     $00C4
        lda     $5,s            ; lhs high word
        sta     $00C6
        lda     #$0000
        sta     $00C8           ; accumulator low word
        sta     $00CA           ; accumulator high word
        ldx     #$0020          ; 32 shift/add steps
@LLoop: lsr     $00C2           ; rhs >>= 1 across both words; with 16
        ror     $00C0           ; bit accumulators the chain must run
        bcc     @LSkip          ; from the high word down to the low
        clc                     ; one, so C carries the tested rhs bit
        lda     $00C8
        adc     $00C4
        sta     $00C8
        lda     $00CA
        adc     $00C6
        sta     $00CA           ; addend: acc += lhs
@LSkip: asl     $00C4           ; lhs <<= 1: a left shift chains the
        rol     $00C6           ; other way, low word first
        dex
        bne     @LLoop
        lda     $00C8           ; result low word
        ldx     $00CA           ; result high word
        rts
