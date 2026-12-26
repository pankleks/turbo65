;
; Ullrich von Bassewitz, 2000-06-08
; Christian Kruger, 2018-05-20
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: multiplication for ints
;

        .export         tosumula0, tosmula0
        .export         tosumulax, tosmulax
        .import         popptr1
        .importzp       tmp1, ptr1, ptr4


;---------------------------------------------------------------------------
; 16x16 multiplication routine: low * low has 16 bits, and of the two products
; low * high only the low byte is needed. Both high bytes are often zero or
; small. Changes ptr1, ptr4 and tmp1.

tosmula0:
tosumula0:
        ldx     #0
tosmulax:
tosumulax:
        sta     ptr4
        stx     ptr4+1          ; Save right operand
        jsr     popptr1         ; Get left operand (Y=0 by popptr1)
        tya                     ; Clear byte 1
        ldy     #4              ; Number of bits / 2
        ldx     ptr4+1
        bne     @L0
        ldx     ptr1+1
        bne     mul8x16

@L0:    ldx     ptr4
        stx     tmp1
        lsr     ptr4            ; Get first bit into carry
@L1:
        .repeat 2
        bcc     :+
        clc
        adc     ptr1
:       ror     a
        ror     ptr4
        .endrepeat
        dey
        bne     @L1

; Add left low * right high

        ldx     ptr4+1
        bne     @L3             ; (else both high bytes are zero)
@done:  tax
        lda     ptr4            ; Load the result
        rts

@L2:    asl     ptr1
@L3:    lsr     ptr4+1
        bcc     :+
        clc
        adc     ptr1
        jmp     @L2
:       bne     @L2

; Add left high * right low

        ldx     ptr1+1
        beq     @done
        bne     @L5             ; Branch always

@L4:    asl     tmp1
@L5:    lsr     ptr1+1
        bcc     :+
        clc
        adc     tmp1
        jmp     @L4
:       bne     @L4
        beq     @done           ; Branch always

; The right operand has only 8 bits, the left one more

mul8x16:
        lsr     ptr4            ; Get first bit into carry
@L0:
        .repeat 2
        bcc     :+
        clc
        adc     ptr1
        tax
        lda     ptr1+1          ; hi byte of left op
        adc     ptr4+1          ; (zero at first)
        sta     ptr4+1
        txa
:       ror     ptr4+1
        ror     a
        ror     ptr4
        .endrepeat
        dey
        bne     @L0

        tax
        lda     ptr4            ; Load the result
        rts
