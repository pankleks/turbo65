; n8ldivide.s - cc65 runtime, 65816: long division without signs: ptr1, ptr2 / ptr3, ptr4
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; The quotient goes to ptr1, ptr2, the remainder to regsave and regsave+2. Short and slower, for cl65 --small.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8ldivide
        .importzp       ptr1, ptr2, ptr3, ptr4, regsave
.code
n8ldivide:
        lda     ptr4
        bne     large

; by a number of 16 bits: the high word first, its remainder goes on with the low word. The remainder is in A
        stz     regsave+2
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
        sta     regsave
        rts

; by a larger one: the quotient has 16 bits, and the high word is a remainder already. Its low word is in A
large:  stz     regsave+2
        lda     ptr2
        stz     ptr2
        ldy     #16
@1:     asl     ptr1
        rol     a
        rol     regsave+2
        tax
        bcs     @2
        cmp     ptr3
        lda     regsave+2
        sbc     ptr4
        bcc     @3
@2:     txa
        sec
        sbc     ptr3
        tax
        lda     regsave+2
        sbc     ptr4
        sta     regsave+2
        inc     ptr1
@3:     txa
        dey
        bne     @1
        sta     regsave
        rts
