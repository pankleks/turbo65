;
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: 32by8 => 32 unsigned division
;

        .export         udiv32by8

        .include        "zeropage.inc"


;---------------------------------------------------------------------------
; Divide ptr1:sreg by the low byte of ptr3. Result is in ptr1:sreg, remainder
; in .A. Changes nothing else but .X and .Y. Byte after byte, the highest
; first. Offsets from sreg, which is below ptr1: they don't wrap around in the
; native mode of the 65816.

        .assert sreg < ptr1, lderror, "udiv32by8 needs sreg below ptr1"

udiv32by8:
        lda     #0
        ldx     #1
        jsr     @word
        ldx     #<(ptr1+1-sreg)

@word:  jsr     @byte
        dex
@byte:  tay                     ; The remainder
        bne     @L1
        lda     sreg,x
        cmp     ptr3
        bcs     @L0
        sty     sreg,x          ; Smaller: it is a remainder already
        rts

@L0:    tya
@L1:    ldy     #8
@L2:    rol     sreg,x          ; The last bit of the result comes in
        rol     a
        bcs     @L4
        cmp     ptr3
        bcc     @L3
        sbc     ptr3            ; (the carry stays set)
@L3:    dey
        bne     @L2
        rol     sreg,x
        rts

@L4:    sbc     ptr3            ; The remainder had 9 bits
        sec
        bcs     @L3             ; Branch always
