;
; ptr3 and ptr4 without their signs, for the routines of 'cc65 --turbo'. A is lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bpos
        .importzp       ptr3, ptr4

n8bpos: lda     ptr3+1
        bpl     @L1
        sec
        lda     #0
        sbc     ptr3
        sta     ptr3
        lda     #0
        sbc     ptr3+1
        sta     ptr3+1
@L1:    lda     ptr4+1
        bpl     @L2
        sec
        lda     #0
        sbc     ptr4
        sta     ptr4
        lda     #0
        sbc     ptr4+1
        sta     ptr4+1
@L2:    rts
