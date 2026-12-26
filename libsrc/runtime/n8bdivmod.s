;
; Signed division for the code of 'cc65 --turbo': ptr3 / ptr4 to ptr3, ptr3 % ptr4 to A/X. ptr4, tmp1, tmp2, tmp3 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bdivmod
        .import         n8bmod
        .importzp       ptr3, ptr4, tmp1

n8bdivmod:
        lda     ptr3+1
        eor     ptr4+1
        sta     tmp1
        jsr     n8bmod
        bit     tmp1
        bpl     @L1
        tay
        sec
        lda     #0
        sbc     ptr3
        sta     ptr3
        lda     #0
        sbc     ptr3+1
        sta     ptr3+1
        tya
@L1:    rts
