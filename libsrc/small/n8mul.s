; n8mul.s - cc65 runtime, 65816: A = A * X
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Short and slower, for cl65 --small.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8mul
        .importzp       ptr3, ptr4
.code
n8mul:  sta     ptr3
        stx     ptr4
        tdc
        bra     in
next:   asl     ptr4
in:     lsr     ptr3
        bcc     no
        clc
        adc     ptr4
        bra     next
no:     bne     next
        rts
