;
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: 16by8 => 16 unsigned division
;

        .export         udiv16by8

        .include        "zeropage.inc"


;---------------------------------------------------------------------------
; Divide ptr1 by the low byte of ptr4. Result is in ptr1, remainder in sreg
; and .A. Changes nothing else but .X and .Y.

udiv16by8:
        ldx     #0
        lda     ptr1+1
        cmp     ptr4
        bcs     @both
        stx     ptr1+1          ; Smaller: it is a remainder already
        bcc     @byte           ; Branch always

@both:  inx                     ; First the high byte
        lda     #0
@byte:  ldy     #8
@L0:    rol     ptr1,x          ; The last bit of the result comes in
        rol     a
        bcs     @L3
        cmp     ptr4
        bcc     @L2
        sbc     ptr4            ; (the carry stays set)
@L2:    dey
        bne     @L0
        rol     ptr1,x
        dex
        bpl     @byte
        inx
        stx     sreg+1
        sta     sreg
        rts

@L3:    sbc     ptr4            ; The remainder had 9 bits
        sec
        bcs     @L2             ; Branch always
