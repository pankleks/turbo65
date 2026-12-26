;
; Product of two ints as a long for the code of 'cc65 --turbo': ptr3 * ptr4 to A/X/sreg. ptr4 and Y are lost
;
; (C) 2026, Krzysztof Heim. The licence is that of cc65, see LICENSE.
;

        .export         n8bumull
        .importzp       sreg, ptr3, ptr4

n8bumull:
        lda     #0
        sta     sreg+1
        jsr     @byte           ; the low byte of ptr4
        jsr     @byte           ; the high one
        sta     sreg
        tya
        tax
        lda     ptr4
        rts

; sreg+1/A += low byte of ptr4 * ptr3. The low byte of that goes to ptr4, then its bytes are exchanged. ptr4+1 is in Y

@byte:  ldx     ptr4
        beq     @zero
        ldy     #8
        lsr     ptr4
@L1:    bcc     @L2
        clc
        adc     ptr3
        tax
        lda     ptr3+1
        adc     sreg+1
        sta     sreg+1
        txa
@L2:    ror     sreg+1
        ror     a
        ror     ptr4
        dey
        bne     @L1
@swap:  ldy     ptr4
        ldx     ptr4+1
        stx     ptr4
        sty     ptr4+1
        rts
@zero:  sta     ptr4            ; only move the bytes
        lda     sreg+1
        stx     sreg+1
        jmp     @swap
