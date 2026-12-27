;
; Product of longs for the code of 'cc65 --turbo': ptr1/ptr2 * ptr3/ptr4 to A/X/sreg. ptr1, ptr2, ptr4, tmp1 to tmp4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8blmul
        .import         n8bumull, mulhigh
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4, tmp3, tmp4

n8blmul:
        lda     #0              ; the sum of the high words
        sta     tmp3
        sta     tmp4
        lda     ptr1            ; low * high and high * low: of both only the low word is needed
        ldx     ptr1+1
        jsr     mulhigh
        lda     ptr2
        sta     ptr4
        lda     ptr2+1
        sta     ptr4+1
        lda     ptr3
        ldx     ptr3+1
        jsr     mulhigh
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
