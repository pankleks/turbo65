;
; Krzysztof Heim, 2026-12-27
;
; CC65 runtime: a part of the multiplication of longs, whose high word needs the low word of two products
;

        .export         mulhigh
        .importzp       ptr4, tmp1, tmp2, tmp3, tmp4

; tmp3/tmp4 += .AX * ptr4. Changes ptr4, tmp1, tmp2. ptr4 is often zero or -1

mulhigh:
        sta     tmp1
        stx     tmp2
        lda     ptr4
        and     ptr4+1
        cmp     #$FF
        beq     @minus
@L0:    lda     ptr4
        ora     ptr4+1
        beq     @done
        lsr     ptr4+1
        ror     ptr4
        bcc     @L1
        clc
        lda     tmp1
        adc     tmp3
        sta     tmp3
        lda     tmp2
        adc     tmp4
        sta     tmp4
@L1:    asl     tmp1
        rol     tmp2
        jmp     @L0

@minus: lda     tmp3            ; (the carry is set)
        sbc     tmp1
        sta     tmp3
        lda     tmp4
        sbc     tmp2
        sta     tmp4
@done:  rts
