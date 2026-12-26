;
; Ullrich von Bassewitz, 2011-07-10
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: 8x16 => 24 unsigned multiplication
;

        .export         umul8x16r24, umul8x16r24m
        .export         umul8x16r16, umul8x16r16m

        .include        "zeropage.inc"


;---------------------------------------------------------------------------
; 8x16 => 24 unsigned multiplication routine. Because the overhead for a
; 8x16 => 16 unsigned multiplication routine is small, we will tag it with
; the matching labels, as well.
;
;   LHS         RHS        result          result also in
; -------------------------------------------------------------
;   .AX (ptr3)  ptr1-lo    .XA             ptr1/sreg
;

umul8x16r24:
umul8x16r16:
        sta     ptr3
        stx     ptr3+1

umul8x16r24m:
umul8x16r16m:
        lda     #0              ; Byte 1 is in .A, byte 0 comes into ptr1
        sta     sreg
        ldy     #4              ; Number of bits / 2
        lsr     ptr1            ; Get first bit into carry
@L0:
        .repeat 2
        bcc     :+
        clc
        adc     ptr3
        tax
        lda     ptr3+1
        adc     sreg
        sta     sreg
        txa
:       ror     sreg
        ror     a
        ror     ptr1
        .endrepeat
        dey
        bne     @L0

        tax
        stx     ptr1+1
        lda     ptr1            ; Load the low byte
        rts                     ; Done
