;
; Signed division for the code of 'cc65 --turbo': ptr3 / ptr4 to A/X. ptr3, ptr4, tmp2, tmp3 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bdiv, n8bmod
        .import         n8bpos, n8bumod
        .importzp       ptr3, ptr4, tmp3

n8bdiv: lda     ptr3+1
        eor     ptr4+1
        sta     tmp3
        jsr     n8bpos
        jsr     n8bumod
        lda     ptr3
        ldx     ptr3+1
        jmp     sign

n8bmod: lda     ptr3+1
        sta     tmp3
        jsr     n8bpos
        jsr     n8bumod

sign:   bit     tmp3            ; A/X gets this sign
        bpl     @L1
        clc
        eor     #$FF
        adc     #1
        tay
        txa
        eor     #$FF
        adc     #0
        tax
        tya
@L1:    rts
