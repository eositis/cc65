;
; div32.s — 32 bit division for the apple2gs target.
;
; Same contract as div16.s: the divisor arrives in A (low word) and X
; (high word), the dividend sits on the stack at $3,s (low) and $5,s
; (high). __div32 returns the quotient in A/X, __mod32 the remainder in
; A/X; __udiv32 and __umod32 are the unsigned entries that skip every
; sign step. The caller cleans the stack itself (ply twice). X is dead
; at the call sites on entry and its exit value is part of the result,
; so the core uses X and Y freely; the contract is only A/X on exit
; plus the scratch slots below.
;
; C division truncates toward zero, so the signed core divides the
; magnitudes and applies the signs afterwards: the quotient takes the
; xor of the operand signs, the remainder follows the sign of the
; dividend. Unsigned division is the plain magnitude algorithm, so the
; entries share the divide region and differ only in the sign capture
; and the sign fixups. Staging from the stack lives in the two core
; entry halves, one jsr deep from an entry point, instead of in a
; shared subroutine: every call saves the jsr/rts pair that the old
; three-level stage/sign/core chain paid.
;
; Scratch follows the runtime window ($C0..$DF) of the data page map in
; crt0.s; the compiler window ($E0..$EF) is never touched. Slots:
; dividend $C0/$C2 (shifted out bit by bit), divisor $C4/$C6, quotient
; $C8/$CA (its own words: the rotate in needs no masking of the
; dividend's vacated bits and needs no compare-and-increment pass),
; general path round counter $00CC, operand sign flags $D0 (dividend)
; and $D2 (divisor). The two flags must stay separate words: the sign
; fixups xor them and branch on the whole result, which the old $EE/$EF
; byte pair aliased into one word could not express.
;
; The divide region splits on the divisor high word. With a divisor up
; to $FFFF — every realistic one — the remainder stays under it, so
; between rounds it fits in 16 bits, and doubling it with the incoming
; bit reaches 17 at most: that 17th bit parks in the carry after rol,
; where it means "past any 16 bit divisor", so the subtraction is
; forced and the quotient bit is one; otherwise one cmp decides and
; only a successful round subtracts. Rounds in front where the shifted
; out bit and the remainder are both zero change neither result and
; skip the trial entirely. The round counter is X, which therefore
; exits zero — the remainder high word for free, since the remainder
; never needs more than its low 16 bits.
;
; A divisor above $FFFF can leave a remainder that needs 33 bits, so
; the general path keeps the remainder in [X:A], moves the 33rd bit
; out of the low word with rol a and out of the high word by a second
; rol of X through A, parks the shifted low word in Y, trial subtracts the
; divisor pair, and on a failed round rolls back with an adc — X, which
; the trial never wrote, still holds the old high word there. The
; counter lives in $00CC because X belongs to the remainder, and all 32
; rounds run. That path is about correctness, not speed.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div32
        .export         __mod32
        .export         __udiv32
        .export         __umod32

        .segment "CODE"

; Unsigned core entry: stage the dividend, then fall into the divide
; region. The entries stored the divisor words before the jsr, because
; A/X hold the divisor on entry and staging loads A. One return address
; sits under the arguments, so the stack slots are $5,s and $7,s.

__div32_core_u:
        lda     $5,s            ; dividend low
        sta     $00C0
        lda     $7,s            ; dividend high
        sta     $00C2

; Divide the magnitudes in $00C0/$00C2 by $00C4/$00C6. Leaves the
; quotient in $00C8/$CA and the remainder in [X:A].

__div32_div:
        lda     $00C6           ; divisor high word
        bne     @Lgeneral       ; past $FFFF: the wide remainder path
        lda     #$0000
        sta     $00C8           ; quotient words start at zero so the
        sta     $00CA           ; per-round rol builds them from nothing
        ldx     #$0020          ; 32 shift/subtract rounds; the counter
                                ; exits zero, which is the remainder's
                                ; zero high word
; Leading zero rounds: a zero bit onto a zero remainder changes
; neither result, so the round only shifts and counts. bcs leaves as
; soon as the first one bit surfaces, and that bit is still in the
; carry, exactly where @Lfenter wants it.
@Lfzloop:
        asl     $00C0           ; next dividend bit into the carry
        rol     $00C2
        bcs     @Lfenter
        dex
        bne     @Lfzloop
        rts                     ; dividend was zero: quotient and
                                ; remainder already are zero
@Lfloop:
        asl     $00C0           ; next dividend bit into the carry
        rol     $00C2
@Lfenter:
        rol     a               ; remainder = 2*remainder + bit; the
                                ; carry now holds the 17th bit
        bcs     @Lfforce        ; a 17 bit remainder is past any
                                ; 16 bit divisor: force
        cmp     $00C4           ; the high words are zero, so one
                                ; 16 bit compare decides
        bcc     @Lfbit          ; C = 0: too small, keep the remainder
        sbc     $00C4           ; fits: the cmp left C set, so this is
                                ; an exact subtract
@Lfbit:
        rol     $00C8           ; carry is this round's quotient bit
        rol     $00CA
        dex
        bne     @Lfloop
        rts                     ; remainder below any 16 bit divisor
                                ; in A, X already zero
@Lfforce:
        sbc     $00C4           ; the 17th bit is 2^16, which the word
                                ; subtract drops; C was set, so the
                                ; low half is exact
        sec                     ; forced: quotient bit one
        bra     @Lfbit

; General path (see the header): remainder [X:A], 33rd bit collected
; into the carry, trial subtract with a rollback, counter in $00CC.

@Lgeneral:
        lda     #$0020
        sta     $00CC           ; 32 rounds in the slot counter first:
        lda     #$0000          ; this load lands the counter in A, and
        sta     $00C8           ; A is the low half of the [X:A]
        sta     $00CA           ; remainder, so the pair and the
        tax                     ; remainder zero AFTER it, never before
@Lgloop:
        asl     $00C0           ; next dividend bit into the carry
        rol     $00C2
        rol     a               ; remainder low = 2*low + bit
        tay                     ; park it; the high word needs A
        txa                     ; the high word cannot rol in place:
        rol     a               ; A owes it a turn, which also carries
        tax                     ; the 33rd bit out into the carry
        tya                     ; low back, the flags survive
        bcs     @Lgforce        ; 33 bits are past any 32 bit divisor
        sec
        sbc     $00C4           ; trial subtract the divisor pair
        tay                     ; park the trial low
        txa
        sbc     $00C6           ; C = 1 means the trial did not borrow
        bcs     @Lgfit
        tya                     ; too small: undo the low half; X was
        adc     $00C4           ; never written and holds the old high
        clc                     ; quotient bit zero
        bra     @Lgbit
@Lgfit:
        tax                     ; commit the trial high word
        tya                     ; and the trial low word; C = 1
@Lgbit:
        rol     $00C8           ; carry is this round's quotient bit
        rol     $00CA
        dec     $00CC
        bne     @Lgloop
        rts                     ; remainder in [X:A], below the divisor
@Lgforce:
        sbc     $00C4           ; C is already set: the pair subtract
        tay                     ; drops the 2^32 that was the 33rd bit
        txa
        sbc     $00C6
        tax
        tya
        sec                     ; forced: quotient bit one
        bra     @Lgbit

; Signed core entry: stage, capture the operand signs into $D0/$D2 and
; replace both operands by their magnitudes (the fixups then xor the
; flags, which are one per negative operand here: equal signs xor to
; zero, differing signs to one, so beq still means "keep the value"),
; then join the divide region. The jump is absolute because the
; distance back to __div32_div can exceed a branch.

__div32_core_s:
        lda     $5,s            ; dividend low
        sta     $00C0
        lda     $7,s            ; dividend high
        sta     $00C2
        lda     $00C2
        bpl     @Ldpos
        lda     #$0001
        sta     $00D0           ; dividend was negative
        lda     $00C0
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the dividend low
        sta     $00C0
        lda     $00C2
        eor     #$FFFF
        adc     #$0000          ; add the carry from the low word
        sta     $00C2
        jmp     @Ldnext
@Ldpos: stz     $00D0
@Ldnext:
        lda     $00C6
        bpl     @Lvpos
        lda     #$0001
        sta     $00D2           ; divisor was negative
        lda     $00C4
        eor     #$FFFF
        clc
        adc     #$0001          ; magnitude of the divisor low
        sta     $00C4
        lda     $00C6
        eor     #$FFFF
        adc     #$0000
        sta     $00C6
        jmp     @Lvnext
@Lvpos: stz     $00D2
@Lvnext:
        jmp     __div32_div

; Signed entries: divide the magnitudes, then fix up the sign.

__div32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_core_s
        lda     $00D0           ; quotient sign is the xor of the
        eor     $00D2           ; operand signs
        beq     @Lqpos
        lda     $00C8           ; negate the quotient pair
        eor     #$FFFF
        clc
        adc     #$0001
        tay
        lda     $00CA
        eor     #$FFFF
        adc     #$0000
        tax
        tya
        rts
@Lqpos: lda     $00C8
        ldx     $00CA
        rts

__mod32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_core_s  ; remainder in A/X: it is always below
                                ; the magnitude of the divisor, and on
                                ; the fast path X exits zero with the
                                ; round counter, so two words suffice
        tay                     ; the flag test needs A: park the rest
        lda     $00D0
        beq     @Lrpos          ; remainder follows the dividend sign
        tya
        eor     #$FFFF
        clc
        adc     #$0001
        tay                     ; negate the pair through the carry
        txa
        eor     #$FFFF
        adc     #$0000
        tax
        tya
        rts
@Lrpos: tya
        rts

; Unsigned entries: magnitude division is the whole algorithm; skip
; __div32_core_s and both sign fixups. A dividend with bit 31 set (for
; example 3000000000) must NOT be negated here — that is exactly the
; failure the unsigned entries exist to prevent.

__udiv32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_core_u
        lda     $00C8
        ldx     $00CA
        rts

__umod32:
        sta     $00C4           ; divisor low
        stx     $00C6           ; divisor high
        jsr     __div32_core_u  ; remainder already in A/X
        rts
