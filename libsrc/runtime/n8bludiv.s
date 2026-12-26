;
; Division of longs for the code of 'cc65 --turbo': ptr1/ptr2 / ptr3/ptr4 to A/X/sreg. ptr1, ptr2, tmp1 to tmp4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bludiv, n8blumod
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4, tmp1, tmp2, tmp3, tmp4

n8bludiv:
        jsr     divide
        lda     ptr2
        sta     sreg
        lda     ptr2+1
        sta     sreg+1
        lda     ptr1
        ldx     ptr1+1
        rts

n8blumod:                       ; the quotient to ptr1/ptr2, the rest to A/X/sreg
        jsr     divide
        ldx     tmp3
        stx     sreg
        ldx     tmp4
        stx     sreg+1
        ldx     tmp2
        rts

divide:                         ; the quotient to ptr1/ptr2, the rest to A, tmp2 to tmp4
        ldy     #0
        sty     tmp2
        sty     tmp3
        sty     tmp4
        lda     ptr4
        ora     ptr4+1
        beq     @small
        jmp     long
@small:
        ldx     #3
        tya
        cpy     ptr3+1
        bne     word

; By less than 256: byte after byte, the highest first

@byte:  tay                     ; the rest
        bne     @L1
        lda     ptr1,x
        cmp     ptr3
        bcs     @L0
        sty     ptr1,x          ; smaller: it is a rest already
        dex
        bpl     @byte
        rts
@L0:    tya
@L1:    ldy     #8
@L2:    rol     ptr1,x          ; the last bit of the quotient comes in
        rol     a
        bcs     @L4
        cmp     ptr3
        bcc     @L3
        sbc     ptr3            ; (the carry stays set)
@L3:    dey
        bne     @L2
        rol     ptr1,x
        dex
        bpl     @byte
        rts
@L4:    sbc     ptr3            ; the rest had 9 bits
        sec
        bcs     @L3             ; (always)

; By less than 65536, the rest in A and tmp2

word:   ldy     tmp2
        bne     @L1
        sta     tmp1
        lda     ptr1,x
        cmp     ptr3
        lda     tmp1
        sbc     ptr3+1
        lda     tmp1
        bcs     @L1
        sta     tmp2            ; the rest with one byte more is still smaller
        lda     ptr1,x
        sty     ptr1,x
        dex
        bpl     word
        rts
@L1:    ldy     #8
@L2:    rol     ptr1,x
        rol     a
        rol     tmp2
        sta     tmp1
        bcs     @L4             ; (17 bits)
        cmp     ptr3
        lda     tmp2
        sbc     ptr3+1
        bcc     @L3
        sta     tmp2
        lda     tmp1
        sbc     ptr3
        sec
        bcs     @L5             ; (always)
@L3:    lda     tmp1
@L5:    dey
        bne     @L2
        rol     ptr1,x
        dex
        bpl     word
        rts
@L4:    sbc     ptr3
        sta     tmp1
        lda     tmp2
        sbc     ptr3+1
        sta     tmp2
        lda     tmp1
        sec
        bcs     @L5             ; (always)

; By 65536 or more: the quotient has 16 bits, or 8 if the highest three bytes are smaller. The bits come from ptr2, the quotient goes there

long:   lda     ptr1+1
        cmp     ptr3
        lda     ptr2
        sbc     ptr3+1
        lda     ptr2+1
        sbc     ptr4
        tya
        sbc     ptr4+1
        bcs     @two
        lda     ptr2
        sta     tmp2
        lda     ptr2+1
        sta     tmp3
        sty     ptr2
        lda     ptr1
        sta     ptr2+1
        lda     ptr1+1
        ldy     #8
        bne     @L1             ; (always)
@two:   ldx     ptr2+1
        stx     tmp2
        ldx     ptr1
        ldy     ptr1+1
        lda     ptr2
        stx     ptr2
        sty     ptr2+1
        ldy     #16
@L1:    asl     ptr2
        rol     ptr2+1
        rol     a
        rol     tmp2
        rol     tmp3
        rol     tmp4
        tax
        cmp     ptr3
        lda     tmp2
        sbc     ptr3+1
        lda     tmp3
        sbc     ptr4
        lda     tmp4
        sbc     ptr4+1
        bcc     @L2
        sta     tmp4
        txa
        sbc     ptr3
        tax
        lda     tmp2
        sbc     ptr3+1
        sta     tmp2
        lda     tmp3
        sbc     ptr4
        sta     tmp3
        inc     ptr2
@L2:    txa
        dey
        bne     @L1
        ldx     ptr2
        stx     ptr1
        ldx     ptr2+1
        stx     ptr1+1
        sty     ptr2
        sty     ptr2+1
        rts
