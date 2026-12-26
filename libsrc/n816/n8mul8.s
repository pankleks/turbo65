; n8mul8.s - cc65 runtime, 65816: A = A * X, two numbers below 256
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X and ptr4.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8mul8
        .importzp       ptr4
.code
n8mul8: dex
        stx     ptr4                    ; one less: the carry is set when it is added
        xba                             ; the factor goes out at the top of A, the product grows below it
        .repeat 8
        asl     a
        bcc     :+
        adc     ptr4
:
        .endrepeat
        rts
