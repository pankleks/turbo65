;
; Product of bytes for the code of 'cc65 --turbo': ptr3 * ptr4 to A/X. ptr3 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bmulb
        .importzp       ptr3, ptr4

n8bmulb:
        lda     #0
        ldy     #4
        lsr     ptr3
@L1:
        .repeat 2
        bcc     :+
        clc
        adc     ptr4
:       ror     a
        ror     ptr3
        .endrepeat
        dey
        bne     @L1
        tax
        lda     ptr3
        rts
