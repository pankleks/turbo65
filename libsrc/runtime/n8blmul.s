;
; Product of longs for the code of 'cc65 --turbo': ptr1/ptr2 * ptr3/ptr4 to A/X/sreg. ptr1, ptr2, ptr4, tmp1 to tmp4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8blmul
        .import         n8bumull
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4

n8blmul:
        lda     #0              ; the sum of the high words
        sta     tmp3
        sta     tmp4
        lda     ptr1            ; low * high and high * low: of both only the low word is needed
        ldx     ptr1+1
        jsr     high
        lda     ptr2
        sta     ptr4
        lda     ptr2+1
        sta     ptr4+1
        lda     ptr3
        ldx     ptr3+1
        jsr     high
        lda     ptr1            ; low * low
        sta     ptr4
        lda     ptr1+1
        sta     ptr4+1
        jsr     n8bumull
        tay
        clc
        lda     sreg
        adc     tmp3
        sta     sreg
        lda     sreg+1
        adc     tmp4
        sta     sreg+1
        tya
        rts

; tmp3/tmp4 += A/X * ptr4, which is often 0 or -1

high:   sta     tmp1
        stx     tmp2
        lda     ptr4
        and     ptr4+1
        cmp     #$FF
        beq     @minus
@L1:    lda     ptr4
        ora     ptr4+1
        beq     @done
        lsr     ptr4+1
        ror     ptr4
        bcc     @L2
        clc
        lda     tmp1
        adc     tmp3
        sta     tmp3
        lda     tmp2
        adc     tmp4
        sta     tmp4
@L2:    asl     tmp1
        rol     tmp2
        jmp     @L1
@minus: lda     tmp3            ; (C is 1)
        sbc     tmp1
        sta     tmp3
        lda     tmp4
        sbc     tmp2
        sta     tmp4
@done:  rts
