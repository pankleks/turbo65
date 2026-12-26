;
; Products for the code of 'cc65 --turbo': ptr3 * ptr4 to A/X. ptr3, ptr4, tmp1, tmp2 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bmul, n8bmulb
        .importzp       ptr3, ptr4, tmp1, tmp2

; 16 bits. The loop ends with the highest bit of ptr4

n8bmul: lda     #0
        sta     tmp1
        sta     tmp2
        beq     @L3             ; (always)
@L1:    asl     ptr3
        rol     ptr3+1
@L3:    lsr     ptr4+1
        ror     ptr4
        bcc     @L2
        clc
        lda     tmp1
        adc     ptr3
        sta     tmp1
        lda     tmp2
        adc     ptr3+1
        sta     tmp2
@L2:    lda     ptr4
        ora     ptr4+1
        bne     @L1
        lda     tmp1
        ldx     tmp2
        rts

; 8 bits * 8 bits = 16 bits

n8bmulb:
        lda     #0
        ldx     #8
        lsr     ptr3
@L1:    bcc     @L2
        clc
        adc     ptr4
@L2:    ror     a
        ror     ptr3
        dex
        bne     @L1
        tax
        lda     ptr3
        rts
