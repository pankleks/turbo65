; n8lshift.s - cc65 runtime, 65816: longs (A low, X high) shifted by Y
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8lshl, n8lshr, n8lasr, n8lshlk, n8lshrk, n8lasrk
        .importzp       ptr1, ptr2
.code
; the value in ptr1, ptr2
n8lshl: lda     ptr1
        ldx     ptr2
n8lshlk:dey
        bmi     end
        asl     a
        pha
        txa
        rol     a
        tax
        pla
        bra     n8lshlk
n8lshr: lda     ptr1
        ldx     ptr2
n8lshrk:dey
        bmi     end
        pha
        txa
        lsr     a
        tax
        pla
        ror     a
        bra     n8lshrk
n8lasr: lda     ptr1
        ldx     ptr2
n8lasrk:dey
        bmi     end
        pha
        txa
        cmp     #$8000
        ror     a
        tax
        pla
        ror     a
        bra     n8lasrk
end:    rts
