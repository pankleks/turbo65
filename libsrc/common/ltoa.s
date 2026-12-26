;
; Ullrich von Bassewitz, 11.06.1998
;
; char* ltoa (long value, char* s, int radix);
; char* ultoa (unsigned long value, char* s, int radix);
;

        .export         _ltoa, _ultoa
        .import         popax, popptr1, negeax, udiv32by8
        .import         __hextab, __longminstr
        .importzp       sreg, ptr1, ptr2, ptr3, ptr4

.code

;
; Common subroutine to pop the parameters and put them into core
;

dopop:  sta     ptr3            ; will lose high byte
        jsr     popax           ; get s to ptr2
        sta     ptr2
        stx     ptr2+1
        sta     ptr4            ; save for return
        stx     ptr4+1
        jsr     popptr1         ; get low word of value to ptr1
        jsr     popax           ; get high word of value to sreg
        sta     sreg
        stx     sreg+1
        rts

;
; ltoa
;

_ltoa:  jsr     dopop           ; pop the arguments

; We must handle $80000000 in a special way, since it is the only negative
; number that has no positive 32-bit counterpart

        ldx     sreg+1          ; get high byte
        ldy     ptr3            ; get radix
        cpy     #10
        bne     ultoa
        lda     sreg
        ora     ptr1+1
        ora     ptr1
        bne     L2
        cpx     #$80
        bne     L2

        ldy     #11
L1:     lda     __longminstr,y  ; copy -2147483648
        sta     (ptr2),y
        dey
        bpl     L1
        jmp     L10

; Check if the value is negative. If so, write a - sign and negate the
; number.

L2:     txa                     ; get high byte
        bpl     ultoa
        lda     #'-'

.if .cap(CPU_HAS_ZPIND)
        sta     (ptr2)
.else
        ldy     #0
        sta     (ptr2),y        ; store sign
.endif

        inc     ptr2
        bne     L3
        inc     ptr2+1

L3:     lda     ptr1            ; negate val
        ldx     ptr1+1

        jsr     negeax

        sta     ptr1
        stx     ptr1+1
        jmp     ultoa

;
; utoa
;

_ultoa: jsr     dopop           ; pop the arguments

; Convert to string by dividing and push the result onto the stack

ultoa:  lda     #$00
        pha                     ; sentinel

; Divide val/ptr3 -> val, remainder in a

L5:     jsr     udiv32by8
        tay                     ; get remainder into y
        lda     __hextab,y      ; get hex character
        pha                     ; save char value on stack

        lda     ptr1
        ora     ptr1+1
        ora     sreg
        ora     sreg+1
        bne     L5

; Get the characters from the stack into the string

        ldy     #0
L9:     pla
        sta     (ptr2),y
        beq     L10             ; jump if sentinel
        iny
        bne     L9              ; jump always

; Done! Return the target string

L10:    lda     ptr4
        ldx     ptr4+1
        rts














