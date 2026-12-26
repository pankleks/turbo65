;
; Product of two signed ints as a long for the code of 'cc65 --turbo': ptr3 * ptr4 to A/X/sreg. ptr3, ptr4, tmp3 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bsmull
        .import         n8bpos, n8bumull
        .importzp       sreg, ptr3, ptr4, tmp3

n8bsmull:
        lda     ptr3+1
        eor     ptr4+1
        sta     tmp3
        jsr     n8bpos
        jsr     n8bumull
        bit     tmp3
        bpl     @L1
        clc
        eor     #$FF
        adc     #1
        tay
        txa
        eor     #$FF
        adc     #0
        tax
        lda     sreg
        eor     #$FF
        adc     #0
        sta     sreg
        lda     sreg+1
        eor     #$FF
        adc     #0
        sta     sreg+1
        tya
@L1:    rts
