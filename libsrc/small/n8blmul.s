;
; Product of longs for the code of 'cc65 --turbo': ptr1/ptr2 * ptr3/ptr4 to A/X/sreg. ptr1 to tmp4 are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8blmul
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4, tmp1, tmp2

n8blmul:
        lda     #0
        sta     tmp1
        sta     tmp2
        sta     sreg
        sta     sreg+1
        beq     @L3             ; (always)
@L1:    asl     ptr1
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
@L3:    lsr     ptr4+1
        ror     ptr4
        ror     ptr3+1
        ror     ptr3
        bcc     @L2
        clc
        lda     tmp1
        adc     ptr1
        sta     tmp1
        lda     tmp2
        adc     ptr1+1
        sta     tmp2
        lda     sreg
        adc     ptr2
        sta     sreg
        lda     sreg+1
        adc     ptr2+1
        sta     sreg+1
@L2:    lda     ptr3
        ora     ptr3+1
        ora     ptr4
        ora     ptr4+1
        bne     @L1
        lda     tmp1
        ldx     tmp2
        rts
