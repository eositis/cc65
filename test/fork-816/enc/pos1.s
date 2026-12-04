        .setcpu "65816"
        .p816
        .a16
        .i16
        .segment "CODE"
        .proc   pos1: near
        adc     $01,s
        sbc     $01,s
        and     $01,s
        ora     $01,s
        eor     $01,s
        cmp     $01,s
        adc     $01,s
        lda     ($01,s),y
        sta     $01,s
        ldx     #$0001
        ldy     #$0001
        rep     #$30
        sep     #$20
        pea     $1234
        phb
        pha
        ply
        tsc
        tcs
        xba
        bra     lskip
lskip:  beq     lskip
        jmp     ($00E0)
        .endproc
