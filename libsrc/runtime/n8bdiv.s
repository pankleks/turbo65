;
; Division for the code of 'cc65 --turbo': ptr3 / ptr4 to A/X. ptr3, ptr4, tmp1, tmp2, tmp3 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bdiv, n8bmod, n8budiv, n8bumod
        .importzp       ptr3, ptr4, tmp1, tmp2, tmp3

n8budiv:
        jsr     divide
        lda     ptr3
        ldx     ptr3+1
        rts

n8bumod:
divide:                         ; the quotient to ptr3, the rest to A/X
        ldx     ptr4+1
        bne     @L4
        ldy     #16             ; by a number below 256
        txa
@L1:    asl     ptr3
        rol     ptr3+1
        rol     a
        bcs     @L2
        cmp     ptr4
        bcc     @L3
@L2:    sbc     ptr4
        inc     ptr3
@L3:    dey
        bne     @L1
        rts                     ; (X is 0)

@L4:    lda     ptr3+1          ; the quotient has 8 bits
        sta     tmp1
        ldx     #0
        stx     ptr3+1
        stx     tmp2
        ldx     #8
@L5:    asl     ptr3
        rol     tmp1
        rol     tmp2
        sec
        lda     tmp1
        sbc     ptr4
        tay
        lda     tmp2
        sbc     ptr4+1
        bcc     @L6
        sta     tmp2
        sty     tmp1
        inc     ptr3
@L6:    dex
        bne     @L5
        lda     tmp1
        ldx     tmp2
        rts

n8bdiv: lda     ptr3+1
        eor     ptr4+1
        sta     tmp3
        jsr     positive
        jsr     divide
        lda     ptr3
        ldx     ptr3+1
        jmp     sign

n8bmod: lda     ptr3+1
        sta     tmp3
        jsr     positive
        jsr     divide

sign:   bit     tmp3            ; A/X gets this sign
        bpl     @L1
        clc
        eor     #$FF
        adc     #1
        tay
        txa
        eor     #$FF
        adc     #0
        tax
        tya
@L1:    rts

positive:
        lda     ptr3+1
        bpl     @L1
        sec
        lda     #0
        sbc     ptr3
        sta     ptr3
        lda     #0
        sbc     ptr3+1
        sta     ptr3+1
@L1:    lda     ptr4+1
        bpl     @L2
        sec
        lda     #0
        sbc     ptr4
        sta     ptr4
        lda     #0
        sbc     ptr4+1
        sta     ptr4+1
@L2:    rts
