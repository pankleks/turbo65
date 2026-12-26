; n8sdivide.s - cc65 runtime, 65816: A / X and A % X with signs: the quotient in ptr3, the remainder in A
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y, ptr3, ptr4 and tmp1, tmp2.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8sdivide
        .import         n8divide
        .importzp       ptr3, tmp1
.code
n8sdivide:
        sta     tmp1
        pha                             ; the sign of the remainder
        txa
        eor     tmp1
        pha                             ; the sign of the quotient
        txa
        bpl     @1
        eor     #$FFFF
        inc     a
        tax
@1:     lda     tmp1
        bpl     @2
        eor     #$FFFF
        inc     a
@2:     jsr     n8divide
        plx
        bpl     @3
        tay
        tdc
        sec
        sbc     ptr3
        sta     ptr3
        tya
@3:     plx
        bpl     @4
        eor     #$FFFF
        inc     a
@4:     rts
