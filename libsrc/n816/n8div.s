; n8div.s - cc65 runtime, 65816: A = A / X or A % X with signs
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8div, n8mod
        .import         n8divide
        .importzp       ptr3, ptr4, tmp1
.code
n8div:  jsr     n8mod
        lda     ptr3
        rts

; with signs: the quotient in ptr3, the remainder in A
n8mod:  sta     tmp1                    ; the sign of the remainder
        stx     ptr4
        eor     ptr4
        pha                             ; the sign of the quotient
        lda     ptr4
        bpl     @1
        eor     #$FFFF
        inc     a
@1:     tax
        lda     tmp1
        bpl     @2
        eor     #$FFFF
        inc     a
@2:     jsr     n8divide
        ldy     tmp1
        bpl     @3
        eor     #$FFFF
        inc     a
@3:     plx
        bpl     @4
        pha
        tdc
        sec
        sbc     ptr3
        sta     ptr3
        pla
@4:     rts
