; n8ldiv.s - cc65 runtime, 65816: long division: A, X (high) = ptr1, ptr2 / ptr3, ptr4, or the remainder
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8ludiv, n8lumod, n8ldiv, n8lmod
        .import         n8ldivide
        .importzp       ptr1, ptr2, ptr3, ptr4, regsave
.code
n8ldiv: lda     ptr2
        eor     ptr4
        pha
        jsr     abs
        jsr     n8ludiv
        bra     sign
n8lmod: lda     ptr2
        pha
        jsr     abs
        jsr     n8lumod
sign:   ply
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
n8ludiv:jsr     n8ldivide
        lda     ptr1
        ldx     ptr2
        rts
n8lumod:jsr     n8ldivide
        lda     regsave
        ldx     regsave+2
        rts
