;
; Ullrich von Bassewitz, 07.08.1998
;
; CC65 runtime: division for unsigned ints
;
; Don't use tmp1 here, the signed division tunnels data with it!

        .export         tosudiva0, tosudivax, udiv16
        .import         popptr1, udiv16by8
        .importzp       sreg, ptr1, ptr4


tosudiva0:
        ldx     #$00            ; Clear high byte
tosudivax:
        sta     ptr4
        stx     ptr4+1          ; Save right operand
        jsr     popptr1         ; Get left operand

; Do the division

        jsr     udiv16

; Result is in ptr1, remainder in sreg

        lda     ptr1
        ldx     ptr1+1
        rts

;---------------------------------------------------------------------------
; 16by16 division. Divide ptr1 by ptr4. Result is in ptr1, remainder in sreg
; (see mult-div.s from "The Fridge").
; This is also the entry point for the signed division

byte:   jmp     udiv16by8

udiv16: ldx     ptr4+1
        beq     byte

; If the high byte of rhs is not zero, the quotient has only 8 bits, and the
; high byte of lhs is a remainder already

        lda     #0
        sta     sreg+1
        ldy     ptr1+1
        sta     ptr1+1
        tya
        ldy     #8

L0:     rol     ptr1            ; The last bit of the result comes in
        rol     a
        rol     sreg+1

; Do a subtraction. We do not have enough space to store the intermediate
; result, so we may have to do the subtraction twice.

        tax
        cmp     ptr4
        lda     sreg+1
        sbc     ptr4+1
        bcc     L1

; Overflow, do the subtraction again, this time store the result

        sta     sreg+1          ; We have the high byte already
        txa
        sbc     ptr4            ; byte 0
        tax
        sec                     ; The bit of the result

L1:     txa
        dey
        bne     L0
        rol     ptr1
        sta     sreg
        rts
