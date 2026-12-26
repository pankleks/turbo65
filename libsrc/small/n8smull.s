; n8smull.s - cc65 runtime, 65816: A, X (high) = A * X, two numbers of 16 bits
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Short and slower, for cl65 --small.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8smull, n8umull
        .import         n8lmul
        .importzp       ptr1, ptr2, ptr3, ptr4
.code
n8smull:stz     ptr2
        stz     ptr4
        cmp     #$8000
        bcc     @1
        dec     ptr2
@1:     cpx     #$8000
        bcc     words
        dec     ptr4
words:  sta     ptr1
        stx     ptr3
        jmp     n8lmul
n8umull:stz     ptr2
        stz     ptr4
        bra     words
