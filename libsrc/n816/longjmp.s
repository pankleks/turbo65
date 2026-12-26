; longjmp.s - cc65 runtime, 65816: cc65's longjmp (libsrc/common/longjmp.s, by Ullrich von Bassewitz) for native mode, where
; TXS with an 8-bit X would clear the high byte of S. Called with 8-bit registers, as all functions in assembly.

        .p816
        .smart  off
        .a8
        .i8
        .export         _longjmp
        .import         popptr1
        .importzp       c_sp, ptr1, ptr2
.code
_longjmp:
        sta     ptr2
        stx     ptr2+1
        ora     ptr2+1
        bne     @1
        inc     ptr2                    ; 0 is not allowed: 1
@1:     jsr     popptr1                 ; the buffer (Y = 0)
        lda     (ptr1),y
        iny
        sta     c_sp
        lda     (ptr1),y
        iny
        sta     c_sp+1
        lda     #1
        xba
        lda     (ptr1),y
        iny
        tcs
        lda     (ptr1),y
        iny
        pha
        lda     (ptr1),y
        pha
        lda     ptr2
        ldx     ptr2+1
        rts
