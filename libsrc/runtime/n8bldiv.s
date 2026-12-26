;
; Division of longs for the code of 'cc65 --turbo': ptr1/ptr2 / ptr3/ptr4 to A/X/sreg. ptr1 to tmp4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bldiv, n8blmod, n8bludiv, n8blumod
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4

n8bludiv:
        jsr     divide

quotient:
        lda     ptr2
        sta     sreg
        lda     ptr2+1
        sta     sreg+1
        lda     ptr1
        ldx     ptr1+1
        rts

n8blumod:
        jsr     divide

rest:   lda     tmp3
        sta     sreg
        lda     tmp4
        sta     sreg+1
        lda     tmp1
        ldx     tmp2
        rts

divide:                         ; the quotient to ptr1/ptr2, the rest to tmp1 to tmp4
        lda     #0
        sta     tmp1
        sta     tmp2
        sta     tmp3
        sta     tmp4
        ldy     #32
@L1:    asl     ptr1
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
        rol     tmp1
        rol     tmp2
        rol     tmp3
        rol     tmp4
        bcs     @L3
        lda     tmp4
        cmp     ptr4+1
        bne     @L2
        lda     tmp3
        cmp     ptr4
        bne     @L2
        lda     tmp2
        cmp     ptr3+1
        bne     @L2
        lda     tmp1
        cmp     ptr3
@L2:    bcc     @L4
@L3:    lda     tmp1
        sbc     ptr3
        sta     tmp1
        lda     tmp2
        sbc     ptr3+1
        sta     tmp2
        lda     tmp3
        sbc     ptr4
        sta     tmp3
        lda     tmp4
        sbc     ptr4+1
        sta     tmp4
        inc     ptr1
@L4:    dey
        bne     @L1
        rts

n8bldiv:
        lda     ptr2+1
        eor     ptr4+1
        pha
        jsr     signed
        jsr     quotient
        jmp     sign

n8blmod:
        lda     ptr2+1
        pha
        jsr     signed
        jsr     rest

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

signed:                         ; divide the absolute values
        ldx     #ptr1
        lda     ptr2+1
        jsr     positive
        ldx     #ptr3
        lda     ptr4+1
        jsr     positive
        jmp     divide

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
