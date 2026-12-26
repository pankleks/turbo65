;
; Division for the code of 'cc65 --turbo': ptr3 / ptr4 to A/X. ptr3, tmp2 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8budiv, n8bumod
        .importzp       ptr3, ptr4, tmp2

n8budiv:
        jsr     n8bumod
        lda     ptr3
        ldx     ptr3+1
        rts

n8bumod:                        ; the quotient to ptr3, the rest to A/X
        ldx     ptr4+1
        bne     @word
        lda     ptr3+1          ; by a number below 256
        cmp     ptr4
        bcs     @two
        stx     ptr3+1          ; the high byte is a rest already
        bcc     @byte           ; (always)
@two:   inx
        lda     #0
@byte:  ldy     #8
@L1:    rol     ptr3,x          ; the last bit of the quotient comes in
        rol     a
        bcs     @L3
        cmp     ptr4
        bcc     @L2
        sbc     ptr4            ; (the carry stays set)
@L2:    dey
        bne     @L1
        rol     ptr3,x
        dex
        bpl     @byte
        inx
        rts
@L3:    sbc     ptr4            ; the rest had 9 bits
        sec
        bcs     @L2             ; (always)

@word:  lda     #0              ; the quotient has 8 bits, the high byte is a rest already
        sta     tmp2
        ldy     ptr3+1
        sta     ptr3+1
        tya
        ldy     #8
@L4:    rol     ptr3
        rol     a
        rol     tmp2
        tax
        cmp     ptr4
        lda     tmp2
        sbc     ptr4+1
        bcc     @L5
        sta     tmp2
        txa
        sbc     ptr4
        tax
        sec                     ; the bit of the quotient
@L5:    txa
        dey
        bne     @L4
        rol     ptr3
        ldx     tmp2
        rts
