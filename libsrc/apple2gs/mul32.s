;
; mul32.s — 32 bit multiply for the apple2gs target.
;
; g_mul calls this with the right hand side long in A (low word) and X
; (high word) and the left hand side long on the stack. With the return
; address of the subroutine on top, the left hand side low word is at
; $3,s and its high word at $5,s. The low word of the product only
; depends on the low operand bits, so signed and unsigned operands use
; this one routine. The result comes back in A (low) and X (high); the
; caller cleans the left hand side off the stack (ply, ply) itself. X
; on entry and Y are scratch: the old routine clobbered X already and
; the generated call-site code keeps nothing live in Y across the jsr.
;
; Scratch follows the runtime window of the data page map in crt0.s:
; $C0..$DF belong to the runtime library, $E0..$EF to the compiler. The
; routines below never touch the compiler window, so a library call can
; not clobber a saved primary register (g_save) or swap staging. Slots:
; rhs $C0/$C2, negated multiplicand $C4/$C6; the accumulator is the
; pair [X:A] and the bit under test travels in the carry, so no round
; loads or stores the accumulator.
;
; Like mul16.s the multiplicand is negated once (both words, the +1
; carry chained from the low word) and set-bit rounds sbc it with the
; carry the shift left set, which adds lhs*2^k instead. The doubling is
; asl/rol of the negated pair, which stays negated.
;
; Rounds stop when the rhs runs out instead of running a fixed 32. The
; 32 bit shift runs lsr of the high word then ror of the low word, so
; the low word's bit 0 is the tested carry and the round that empties
; the high word hands the remaining bits to a tail loop that only has
; to shift the low word: seven cycles less per round for every rhs
; below $10000, which is most of them. Logical shifts drain a negative
; rhs through all its set bits; an rhs of zero returns the zero
; accumulator after two rounds.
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
        eor     #$FFFF
        clc
        adc     #$0001
        sta     $00C4           ; -lhs low word
        lda     $5,s            ; lhs high word
        eor     #$FFFF
        adc     #$0000          ; the low carry finishes the negation
        sta     $00C6           ; -lhs high word: one negated pair
        lda     #$0000
        tax                     ; accumulator pair [X:A] = 0
@Lloop:
        lsr     $00C2           ; rhs >>= 1 across both words; the
        beq     @Lhi0           ; chain runs from the high word down,
        ror     $00C0           ; so the low bit 0 ends in the carry
        bcc     @Lskip          ; as the bit under test
        sbc     $00C4           ; C = 1: acc + lhs*2^k, low word
        tay                     ; park the new low word, A owes the
        txa                     ; high word a turn
        sbc     $00C6           ; C = carry out of the low half
        tax
        tya
@Lskip:
        asl     $00C4           ; lhs <<= 1, still negated; a left
        rol     $00C6           ; shift chains low word first
        bra     @Lloop
@Lhi0:
        ror     $00C0           ; the round that drained the high word
        bra     @Tbody          ; still tests one bit through the ror
@Tloop:
        lsr     $00C0           ; the high word is gone: a lone lsr
        beq     @Tlast          ; shifts, tests and flags the last set
@Tbody:                         ; bit of the rhs all at once
        bcc     @Tshift
        sbc     $00C4
        tay
        txa
        sbc     $00C6
        tax
        tya
@Tshift:
        asl     $00C4
        rol     $00C6
        bra     @Tloop
@Tlast:
        bcc     @Tret           ; final bit zero: acc is the product
        sbc     $00C4           ; final bit one: add before doubling
        tay
        txa
        sbc     $00C6
        tax
        tya                     ; product in A/X
@Tret:
        rts
