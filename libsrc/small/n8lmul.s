; n8lmul.s - cc65 runtime, 65816: long multiplication: A, X (high) = ptr1, ptr2 * ptr3, ptr4
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Short and slower, for cl65 --small.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8lmul
        .importzp       ptr1, ptr2, ptr3, ptr4, sreg, regsave, tmp1
.code
; The 32 bits of low * low, and the low words of the two products low * high for the high word
n8lmul: stz     sreg
        lda     ptr1
        ldx     ptr4
        jsr     cross
        lda     ptr3
        ldx     ptr2
        jsr     cross
        ldy     #16
        lda     ptr1
        ldx     ptr3
        cpx     #$0100                  ; a number of 8 bits: half of the steps
        bcc     @small
        cmp     #$0100
        bcs     @go
        sta     ptr3
        stx     ptr1
@small: ldy     #8
@go:    tyx
        tdc
        lsr     ptr3
@1:     bcc     @2
        clc
        adc     ptr1
@2:     ror     a                       ; the product comes in where the factor goes out
        ror     ptr3
        dey
        bne     @1
        cpx     #8
        beq     @byte
        clc
        adc     sreg
        tax
        lda     ptr3
        rts
@byte:  sta     ptr4                    ; ptr3+1 to ptr3+3
        stz     tmp1
        lda     ptr4+1
        clc
        adc     sreg
        tax
        lda     ptr3+1
        rts

; sreg = sreg + A * X. X is often 0 or the sign of a number
cross:  cpx     #0
        beq     @end
        cpx     #$FFFF
        beq     @minus
        sta     regsave
        stx     tmp1
        tdc
        bra     @in
@next:  asl     regsave
@in:    lsr     tmp1
        bcc     @no
        clc
        adc     regsave
        bra     @next
@no:    bne     @next
        clc
        adc     sreg
        sta     sreg
@end:   rts
@minus: eor     #$FFFF
        sec
        adc     sreg
        sta     sreg
        rts
