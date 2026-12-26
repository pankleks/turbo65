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
        ldy     #0
        sty     tmp3
        sty     tmp4
        lda     ptr4
        ora     ptr4+1
        beq     small

; By 65536 or more: the quotient has 16 bits. ptr2 is the lower half of the number and gets the quotient

        lda     ptr2
        sta     tmp1
        lda     ptr2+1
        sta     tmp2
        lda     ptr1
        sta     ptr2
        lda     ptr1+1
        sta     ptr2+1
        ldx     #16
@L1:    asl     ptr2
        rol     ptr2+1
        rol     tmp1
        rol     tmp2
        rol     tmp3
        rol     tmp4
        bcs     @L2
        lda     tmp1
        cmp     ptr3
        lda     tmp2
        sbc     ptr3+1
        lda     tmp3
        sbc     ptr4
        lda     tmp4
        sbc     ptr4+1
        bcc     @L3
@L2:    lda     tmp1            ; (C is 1)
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
        inc     ptr2
@L3:    dex
        bne     @L1
        lda     ptr2
        sta     ptr1
        lda     ptr2+1
        sta     ptr1+1
        stx     ptr2
        stx     ptr2+1
        rts

; By less than 65536. The highest bytes that are 0 need no work

small:  sty     tmp2
        ldy     #32
@L1:    lda     ptr2+1
        bne     @L2
        ldx     ptr2
        stx     ptr2+1
        ldx     ptr1+1
        stx     ptr2
        ldx     ptr1
        stx     ptr1+1
        sta     ptr1
        tya
        sec
        sbc     #8
        tay
        bne     @L1
        sta     tmp1            ; 0 / something
        rts
@L2:    lda     #0
        ldx     ptr3+1
        bne     word

; By less than 256

@L3:    asl     ptr1
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
        rol     a
        bcs     @L4
        cmp     ptr3
        bcc     @L5
@L4:    sbc     ptr3
        inc     ptr1
@L5:    dey
        bne     @L3
        sta     tmp1
        rts

word:   asl     ptr1
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
        rol     a
        rol     tmp2
        bcs     @L1             ; (17 bits)
        tax
        sec
        sbc     ptr3
        sta     tmp1
        lda     tmp2
        sbc     ptr3+1
        bcs     @L2
        txa
        bcc     @L3
@L1:    sbc     ptr3
        sta     tmp1
        lda     tmp2
        sbc     ptr3+1
@L2:    sta     tmp2
        lda     tmp1
        inc     ptr1
@L3:    dey
        bne     word
        sta     tmp1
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
