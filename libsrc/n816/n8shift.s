; n8shift.s - cc65 runtime, 65816: A shifted by Y
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8shl, n8shr, n8asr
.code
n8shl:  dey
        bmi     end
        asl     a
        bra     n8shl
n8shr:  dey
        bmi     end
        lsr     a
        bra     n8shr
n8asr:  dey
        bmi     end
        cmp     #$8000
        ror     a
        bra     n8asr
end:    rts
