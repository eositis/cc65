;
; div16.s — 16 bit division for the apple2gs target.
;
; Contract with g_div/g_mod: the divisor arrives in A (the 16 bit
; primary register), the dividend sits on the caller's stack at $3,s
; below the return address. __div16/__udiv16 return the quotient in A,
; __mod16/__umod16 the remainder in A. The caller cleans the stack
; itself (ply). __udiv16/__umod16 skip every sign step; the signed
; entries divide the magnitudes and fix the signs afterwards, because
; C truncates toward zero. Division by zero and INT_MIN / -1 are
; undefined behaviour and not handled.
;
; Scratch follows the runtime window ($C0..$DF) of the data page map in
; crt0.s; the compiler window ($E0..$EF) is never touched. Slots:
; dividend $C0, quotient $C2, divisor $C4, operand sign flags $D0
; (dividend) and $D2 (divisor). The quotient gets its own word: the
; shift-in algorithm used to set quotient bits in the dividend's
; vacated low bits with inc, which needed a compare pass and a
; separate subtract pass and kept the 17th remainder bit in a rolled
; direct page word.
;
; The core is the shift/subtract loop with the remainder in A only:
; each round shifts one dividend bit into the remainder through the
; carry (asl of the dividend, rol of the remainder), so a remainder
; that is doubled past 16 bits leaves its 17th bit in the carry flag
; instead of a rolled word. That bit means the remainder grew past any
; 16 bit divisor, so the subtraction is forced and the quotient bit is
; one; otherwise a single cmp decides and only a successful round
; subtracts (cmp leaves the remainder in A, so a failing round stores
; nothing — the old code compared, then subtracted again). Rounds at
; the front of the number where the shifted-out bit and the remainder
; are both zero cannot change either result, so they skip the trial
; entirely; a typical dividend of a few thousand bits spends nearly
; half its rounds there.
;
; The quotient word is rotated in with every round — the carry already
; holds this round's quotient bit on every path (cmp outcome, subtract
; outcome, or the force). The loop counter is a register; inc/dec do
; not disturb the carry on the 65816, so the quotient bit survives the
; back edge.
;
; Staging and the sign capture live in two core entry halves rather
; than in shared subroutines: __div16_core_u stages and falls into the
; divide region, __div16_core_s stages, captures the signs and jumps
; back to it. Every call pays one jsr/rts pair instead of the two or
; three the old stage/sign/core chain cost, and each entry reads the
; dividend at $5,s, exactly one return address under its $3,s.
;

        .setcpu "65816"
        .p816
        .a16
        .i16

        .export         __div16
        .export         __mod16
        .export         __udiv16
        .export         __umod16

        .segment "CODE"

; Unsigned core entry: stage the dividend from the caller's stack and
; fall into the divide region below. The entry stored the divisor
; before the jsr, because A holds it on entry and staging loads A. One
; return address sits under the argument, so the dividend, the caller's
; $3,s, is at $5,s here.

__div16_core_u:
        lda     $5,s
        sta     $00C0

; Divide the magnitude in $00C0 by the magnitude in $00C4. Leaves the
; quotient in $00C2 and the remainder in A. Zero dividend terminates
; through the counter; both then are zero.

__div16_div:
        lda     #$0000
        sta     $00C2           ; quotient word starts at zero so the
        ldx     #$0010          ; per-round rol builds it from nothing
; Leading zero rounds: a zero bit onto a zero remainder changes
; neither the remainder (still zero) nor the quotient (still zero), so
; such a round only shifts and counts. bcs leaves as soon as the first
; one bit surfaces; the pending bit is still in the carry then, which
; is exactly where @Lenter wants it.
@Lzeros:
        asl     $00C0           ; next dividend bit into the carry
        bcs     @Lenter
        dex
        bne     @Lzeros
        rts                     ; dividend was zero: quotient and
                                ; remainder already are zero
@Lloop:
        asl     $00C0           ; next dividend bit into the carry
@Lenter:
        rol     a               ; remainder = 2*remainder + bit; the
                                ; carry now holds the 17th bit
        bcs     @Lforce         ; a 17 bit remainder is past any
                                ; 16 bit divisor: force
        cmp     $00C4           ; trial subtract without touching A
        bcc     @Lbit           ; C = 0: too small, keep the remainder
        sbc     $00C4           ; fits: remainder = remainder - divisor
@Lbit:
        rol     $00C2           ; carry is this round's quotient bit
        dex
        bne     @Lloop
        rts
@Lforce:
        sbc     $00C4           ; the 17th bit is 2^16, which the word
                                ; subtract drops; C was set, so the
                                ; low half is exact
        sec                     ; forced: quotient bit one
        bra     @Lbit

; Signed core entry: stage, capture the operand signs into $D0/$D2 and
; replace both operands by their magnitudes, then join the divide
; region. Called by the signed entries only. The flag is a full mask:
; $FFFF for negative, $0000 for positive. Using the mask as the operand
; of the eor yields ~dividend, so clc/adc turns it into the magnitude,
; and the fixups xor the two flags: equal signs xor to zero, differing
; signs to $FFFF, so beq still means "keep the quotient". The way back
; to __div16_div is a branch; the divide region between them is far
; below the branch reach.

__div16_core_s:
        lda     $5,s
        sta     $00C0
        lda     $00C0
        bpl     @Ldpos
        lda     #$FFFF          ; mask, kept as the sign flag
        sta     $00D0
        eor     $00C0           ; $FFFF xor D is ~D
        clc
        adc     #$0001          ; magnitude of the dividend
        sta     $00C0
        jmp     @Ldnext
@Ldpos: stz     $00D0
@Ldnext:
        lda     $00C4
        bpl     @Lvpos
        lda     #$FFFF
        sta     $00D2           ; divisor was negative
        eor     $00C4
        clc
        adc     #$0001          ; magnitude of the divisor
        sta     $00C4
        jmp     @Lvnext
@Lvpos: stz     $00D2
@Lvnext:
        bra     __div16_div

; Signed entries: divide the magnitudes, then fix up the sign.

__div16:
        sta     $00C4           ; divisor
        jsr     __div16_core_s
        lda     $00D0           ; quotient sign is the xor of the
        eor     $00D2           ; operand signs
        beq     @Lqpos
        lda     $00C2
        eor     #$FFFF
        clc
        adc     #$0001
        rts
@Lqpos:
        lda     $00C2
        rts

__mod16:
        sta     $00C4           ; divisor
        jsr     __div16_core_s  ; remainder in A, below any divisor
        tax                     ; the flag test needs A, park the rest
        lda     $00D0
        beq     @Lrpos          ; remainder follows the dividend sign
        txa
        eor     #$FFFF
        clc
        adc     #$0001
        rts
@Lrpos:
        txa
        rts

; Unsigned entries: magnitude division is the whole algorithm; skip
; __div16_core_s and both sign fixups. A dividend with bit 15 set must
; NOT be negated here — that is exactly the failure the unsigned
; entries exist to prevent.

__udiv16:
        sta     $00C4           ; divisor
        jsr     __div16_core_u
        lda     $00C2
        rts

__umod16:
        sta     $00C4           ; divisor
        jsr     __div16_core_u  ; remainder already in A
        rts
