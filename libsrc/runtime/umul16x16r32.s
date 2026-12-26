;
; Ullrich von Bassewitz, 2010-11-02
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: 16x16 => 32 unsigned multiplication
;

        .export         umul16x16r32, umul16x16r32m
        .export         umul16x16r16, umul16x16r16m

        .include        "zeropage.inc"


;---------------------------------------------------------------------------
; 16x16 => 32 unsigned multiplication routine. Because the overhead for a
; 16x16 => 16 unsigned multiplication routine is small, we will tag it with
; the matching labels, as well.
;
;  routine         LHS         RHS        result          result also in
; -----------------------------------------------------------------------
;  umul16x16r32    ax          ptr1       ax:sreg          ptr1:sreg
;  umul16x16r32m   ptr3        ptr1       ax:sreg          ptr1:sreg
;
; ptr3 is left intact by the routine.
;

umul16x16r32:
umul16x16r16:
        sta     ptr3
        stx     ptr3+1

umul16x16r32m:
umul16x16r16m:
        lda     #0
        sta     sreg+1
        jsr     @byte           ; The low byte of RHS
        jsr     @byte           ; The high byte
        sta     sreg
        tya                     ; Byte 1 of the result
        tax
        lda     ptr1            ; Load the result
        rts                     ; Done

; sreg+1/.A += ptr1-lo * ptr3. The low byte of that goes to ptr1, then the
; bytes of ptr1 are exchanged. Returns ptr1+1 in .Y

@byte:  ldx     ptr1
        beq     @zero
        ldy     #8              ; Number of bits
        lsr     ptr1            ; Get first bit into carry
@L0:    bcc     @L1

        clc
        adc     ptr3
        tax
        lda     ptr3+1
        adc     sreg+1
        sta     sreg+1
        txa

@L1:    ror     sreg+1
        ror     a
        ror     ptr1
        dey
        bne     @L0

@swap:  ldy     ptr1
        ldx     ptr1+1
        stx     ptr1
        sty     ptr1+1
        rts

@zero:  sta     ptr1            ; Only move the bytes
        lda     sreg+1
        stx     sreg+1
        jmp     @swap
