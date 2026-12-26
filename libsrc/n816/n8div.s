; n8div.s - cc65 runtime, 65816: A = A / X or A % X with signs
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y, ptr3, ptr4 and tmp1, tmp2.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8div, n8mod
        .import         n8divide
        .importzp       ptr3, tmp1
.code
n8div:  sta     tmp1
        txa
        eor     tmp1
        pha                             ; the sign of the quotient
        jsr     abs
        lda     ptr3
        bra     sign

n8mod:  sta     tmp1
        pha                             ; the sign of the remainder
        jsr     abs
sign:   plx
        bpl     @1
        eor     #$FFFF
        inc     a
@1:     rts

; both numbers without their signs
abs:    txa
        bpl     @1
        eor     #$FFFF
        inc     a
        tax
@1:     lda     tmp1
        bpl     @2
        eor     #$FFFF
        inc     a
@2:     jmp     n8divide
