; n8ldiv.s - cc65 runtime, 65816: long division: A, X (high) = ptr1, ptr2 / ptr3, ptr4, or the remainder
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8ludiv, n8lumod, n8ldiv, n8lmod
        .importzp       ptr1, ptr2, ptr3, ptr4, sreg, regsave, tmp1
.code
n8ldiv: lda     ptr2
        eor     ptr4
        pha
        jsr     abs
        jsr     divide
        lda     ptr1
        ldx     ptr2
        ply
        bmi     neg
        rts
n8lmod: lda     ptr2
        pha
        jsr     abs
        jsr     divide
        lda     sreg
        ldx     regsave
        ply
        bmi     neg
        rts
neg:    eor     #$FFFF                  ; A, X = - A, X
        clc
        adc     #1
        tay
        txa
        eor     #$FFFF
        adc     #0
        tax
        tya
        rts
abs:    lda     ptr4
        bpl     @1
        tax
        lda     ptr3
        jsr     neg
        sta     ptr3
        stx     ptr4
@1:     lda     ptr2
        bpl     @2
        tax
        lda     ptr1
        jsr     neg
        sta     ptr1
        stx     ptr2
@2:     rts
n8ludiv:jsr     divide
        lda     ptr1
        ldx     ptr2
        rts
n8lumod:jsr     divide
        lda     sreg
        ldx     regsave
        rts

; ptr1, ptr2 = the quotient; sreg, regsave = the remainder
divide: lda     ptr4
        bne     large

; by a number of 16 bits: the high word first, its remainder goes on with the low word. The remainder is in A
        stz     regsave
        lda     ptr2
        cmp     ptr3
        bcc     @low                    ; the high word of the quotient is 0
        tdc
        ldy     #16
@1:     asl     ptr2
        rol     a
        bcs     @2
        cmp     ptr3
        bcc     @3
@2:     sbc     ptr3
        inc     ptr2
@3:     dey
        bne     @1
        bra     @go
@low:   stz     ptr2
@go:    ldy     #16
@4:     asl     ptr1
        rol     a
        bcs     @5
        cmp     ptr3
        bcc     @6
@5:     sbc     ptr3
        inc     ptr1
@6:     dey
        bne     @4
        sta     sreg
        rts

; by a larger one: the quotient has 16 bits, and the high word is a remainder already. Its low word is in A
large:  stz     regsave
        lda     ptr2
        stz     ptr2
        ldy     #16
@1:     asl     ptr1
        rol     a
        rol     regsave
        tax
        bcs     @2
        cmp     ptr3
        lda     regsave
        sbc     ptr4
        bcc     @3
@2:     txa
        sec
        sbc     ptr3
        tax
        lda     regsave
        sbc     ptr4
        sta     regsave
        inc     ptr1
@3:     txa
        dey
        bne     @1
        sta     sreg
        rts
