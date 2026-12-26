; n8udiv.s - cc65 runtime, 65816: A = A / X or A % X without signs
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Short and slower, for cl65 --small.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8udiv, n8umod, n8divide
        .importzp       ptr3, ptr4
.code
n8udiv: jsr     n8divide
        lda     ptr3
        rts

; A / X, the quotient in ptr3, the remainder in A
n8umod:
n8divide:
        sta     ptr3
        stx     ptr4
        ldy     #16
        cpx     #$0100
        bcs     @8                      ; the quotient has only 8 bits: the high byte is a remainder already
        cmp     #$0100
        bcs     @0
@8:     ldy     #8
        and     #$00FF
        xba
        ldx     ptr3
        sta     ptr3
        txa
        and     #$FF00
        xba
        bra     @1
@0:     tdc
@1:     asl     ptr3
        rol     a
        bcs     @2
        cmp     ptr4
        bcc     @3
@2:     sbc     ptr4
        inc     ptr3
@3:     dey
        bne     @1
        rts
