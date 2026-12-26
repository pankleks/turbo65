;
; Product for the code of 'cc65 --turbo': ptr3 * ptr4 to A/X. ptr3, ptr4, tmp1 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bmul
        .import         n8bmulb
        .importzp       ptr3, ptr4, tmp1

; low * low has 16 bits, and of the two products low * high only the low byte is needed. The high bytes are often 0 or small

n8bmul: ldx     ptr4+1
        bne     @both
        ldx     ptr3+1
        bne     @long
        jmp     n8bmulb

@both:  ldx     ptr4
        stx     tmp1
        lda     #0
        ldy     #4
        lsr     ptr4
@L1:
        .repeat 2
        bcc     :+
        clc
        adc     ptr3
:       ror     a
        ror     ptr4
        .endrepeat
        dey
        bne     @L1
        beq     @L3             ; (always)
@L2:    asl     ptr3            ; + low * high of ptr4
@L3:    lsr     ptr4+1
        bcc     :+
        clc
        adc     ptr3
        jmp     @L2
:       bne     @L2
        ldx     ptr3+1
        beq     @done
        bne     @L5             ; (always)
@L4:    asl     tmp1            ; + low * high of ptr3
@L5:    lsr     ptr3+1
        bcc     :+
        clc
        adc     tmp1
        jmp     @L4
:       bne     @L4
@done:  tax
        lda     ptr4
        rts

@long:  lda     #0              ; 16 bits * 8 bits
        ldy     #4
        lsr     ptr4
@L6:
        .repeat 2
        bcc     :+
        clc
        adc     ptr3
        tax
        lda     ptr3+1
        adc     ptr4+1          ; (0 at first)
        sta     ptr4+1
        txa
:       ror     ptr4+1
        ror     a
        ror     ptr4
        .endrepeat
        dey
        bne     @L6
        tax
        lda     ptr4
        rts
