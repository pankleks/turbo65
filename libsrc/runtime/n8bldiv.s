;
; Signed division of longs for the code of 'cc65 --turbo': ptr1/ptr2 / ptr3/ptr4 to A/X/sreg. ptr1 to tmp4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bldiv, n8blmod
        .import         n8bludiv, n8blumod
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4

n8bldiv:
        lda     ptr2+1
        eor     ptr4+1
        pha
        jsr     signed
        jsr     n8bludiv
        jmp     sign

n8blmod:
        lda     ptr2+1
        pha
        jsr     signed
        jsr     n8blumod

sign:   tay                     ; A/X/sreg gets the sign that is on the stack
        pla
        bpl     @L1
        sec
        tya
        eor     #$FF
        adc     #0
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
@L1:    tya
        rts

signed:                         ; the absolute values
        ldx     #ptr1
        lda     ptr2+1
        jsr     positive
        ldx     #ptr3
        lda     ptr4+1

positive:
        bpl     @L2
        ldy     #4
        sec
@L1:    lda     #0
        sbc     $00,x
        sta     $00,x
        inx
        dey
        bne     @L1
@L2:    rts
