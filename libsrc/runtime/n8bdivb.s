;
; Division of bytes for the code of 'cc65 --turbo': ptr3 / ptr4 to A/X. ptr3 is lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8budivb, n8bumodb
        .importzp       ptr3, ptr4

n8budivb:
        jsr     n8bumodb
        lda     ptr3
        rts

n8bumodb:                       ; the quotient to ptr3
        lda     #0
        ldx     #8
@L1:    asl     ptr3
        rol     a
        bcs     @L2
        cmp     ptr4
        bcc     @L3
@L2:    sbc     ptr4
        inc     ptr3
@L3:    dex
        bne     @L1
        rts
