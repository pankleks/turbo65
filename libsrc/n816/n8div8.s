; n8div8.s - cc65 runtime, 65816: division by a number below 256
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y and ptr4.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8udiv8, n8div8
        .importzp       ptr4
.code
; A / X, two numbers below 256: the quotient in the low byte of A, the remainder in the high byte
n8udiv8:tay
        txa
        xba
        dec     a
        sta     ptr4
        tya
; A / D, if the quotient is below 256. ptr4 = D * 256 - 1. The remainder grows at the top of A, the quotient comes in below it
n8div8: ldy     #2
@1:
        .repeat 4
        asl     a
        bcs     :+
        cmp     ptr4                    ; (never equal: A is even)
        bcc     :++
:       sbc     ptr4                    ; one less than D * 256: with the 1 of the quotient
:
        .endrepeat
        dey
        bne     @1
        rts
