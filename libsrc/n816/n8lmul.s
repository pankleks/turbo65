; n8lmul.s - cc65 runtime, 65816: long multiplication: A, X (high) = ptr1, ptr2 * ptr3, ptr4
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8lmul
        .import         n8umull                 ; (it doesn't change ptr1 to ptr4 and sreg)
        .importzp       ptr1, ptr2, ptr3, ptr4, sreg
.code
; The 32 bits of low * low, and the low words of the two products low * high for the high word
n8lmul: stz     sreg
        lda     ptr1
        ldx     ptr4
        jsr     cross
        lda     ptr3
        ldx     ptr2
        jsr     cross
        lda     ptr1
        ldx     ptr3
        jsr     n8umull
        tay
        txa
        clc
        adc     sreg
        tax
        tya
        rts

; sreg = sreg + A * X. X is often 0 or the sign of a number
cross:  cpx     #0
        beq     @end
        cpx     #$FFFF
        beq     @minus
        jsr     n8umull
        clc
        adc     sreg
        sta     sreg
@end:   rts
@minus: eor     #$FFFF
        sec
        adc     sreg
        sta     sreg
        rts
