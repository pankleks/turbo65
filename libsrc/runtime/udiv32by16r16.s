;
; Ullrich von Bassewitz, 2009-11-04
;
; CC65 runtime: 32by16 => 16 unsigned division
;

        .export         udiv32by16r16, udiv32by16r16m

        .include        "zeropage.inc"


;---------------------------------------------------------------------------
; 32by16 division. Divide ptr1:ptr2 by ptr3. Result is in ptr1, remainder
; in sreg.
;
;   lhs         rhs           result      result also in    remainder
; -----------------------------------------------------------------------
;   ptr1:ptr2   ptr3          ax          ptr1              sreg
;


udiv32by16r16:
        sta     ptr3
        stx     ptr3+1
udiv32by16r16m:
        lda     ptr2            ; If the high word is smaller than rhs, it is
        cmp     ptr3            ; the remainder of its division already
        lda     ptr2+1
        sbc     ptr3+1
        ldy     #32
        lda     #0
        tax
        bcs     L0a

        ldy     ptr1
        lda     ptr2
        sty     ptr2
        ldy     ptr1+1
        ldx     ptr2+1
        sty     ptr2+1
        ldy     #16

L0a:    stx     sreg+1

L0:     asl     ptr1
        rol     ptr1+1
        rol     ptr2
        rol     ptr2+1
        rol     a
        rol     sreg+1
        tax
        bcs     L2              ; Bit 16 of the remainder

; Do a subtraction. We do not have enough space to store the intermediate
; result, so we may have to do the subtraction twice.

        cmp     ptr3
        lda     sreg+1
        sbc     ptr3+1
        bcc     L1
        txa

; Overflow, do the subtraction (again), this time store the result

L2:     sbc     ptr3            ; byte 0
        tax
        lda     sreg+1
        sbc     ptr3+1
        sta     sreg+1          ; byte 1
        inc     ptr1            ; Set result bit

L1:     txa
        dey
        bne     L0
        sta     sreg
        lda     ptr1
        ldx     ptr1+1
        rts

