;
; Ullrich von Bassewitz, 2010-11-02
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: 8x8 => 16 unsigned multiplication
;

        .export         umul8x8r16, umul8x8r16m
        .importzp       ptr1, ptr3


;---------------------------------------------------------------------------
; 8x8 => 16 unsigned multiplication routine.
;
;   LHS         RHS        result          result in also
; -------------------------------------------------------------
;   .A (ptr3)   ptr1-lo    .XA             ptr1
;

umul8x8r16:
        sta     ptr3
umul8x8r16m:
        lda     #0              ; Clear byte 1
        ldy     #4              ; Number of bits / 2
        lsr     ptr1            ; Get first bit of RHS into carry
@L0:
        .repeat 2
        bcc     :+
        clc
        adc     ptr3
:       ror     a
        ror     ptr1
        .endrepeat
        dey
        bne     @L0

        tax
        stx     ptr1+1          ; Result in .XA and ptr1
        lda     ptr1            ; Load the result
        rts                     ; Done
