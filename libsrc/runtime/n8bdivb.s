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

n8bumodb:                       ; the quotient to ptr3, the rest to A/X
        lda     #0
        ldx     #8
@L1:    rol     ptr3            ; the last bit of the quotient comes in
        rol     a
        cmp     ptr4
        bcc     @L2
        sbc     ptr4            ; (the carry stays set)
@L2:    dex
        bne     @L1
        rol     ptr3
        rts
