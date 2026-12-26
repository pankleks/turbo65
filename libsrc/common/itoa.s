;
; Ullrich von Bassewitz, 31.05.1998
;
; char* itoa (int value, char* s, int radix);
; char* utoa (unsigned value, char* s, int radix);
;

        .export         _itoa, _utoa
        .import         addysp1, udiv16by8
        .import         __hextab
        .importzp       c_sp, ptr1, ptr2, ptr3, ptr4

.rodata
specval:
        .byte   '-', '3', '2', '7', '6', '8', 0
.code

;
; Common subroutine to pop the parameters and put them into core
;

dopop:  sta     ptr4            ; will lose high byte
        ldy     #0
        lda     (c_sp),y
        sta     ptr2
        sta     ptr3
        iny
        lda     (c_sp),y
        sta     ptr2+1
        sta     ptr3+1
        iny
        lda     (c_sp),y
        sta     ptr1
        iny
        lda     (c_sp),y
        sta     ptr1+1
        jmp     addysp1         ; Bump stack pointer

;
; itoa
;

_itoa:  jsr     dopop           ; pop the arguments

; We must handle $8000 in a special way, since it is the only negative
; number that has no positive 16-bit counterpart

        ldy     ptr4            ; get radix
        cpy     #10
        bne     utoa
        cmp     #$00
        bne     L2
        cpx     #$80
        bne     L2

        ldy     #6
L1:     lda     specval,y       ; copy -32768
        sta     (ptr2),y
        dey
        bpl     L1
        jmp     L10

; Check if the value is negative. If so, write a - sign and negate the
; number.

L2:     lda     ptr1+1          ; get high byte
        bpl     utoa
        lda     #'-'
        ldy     #0
        sta     (ptr2),y        ; store sign
        inc     ptr2
        bne     L3
        inc     ptr2+1

L3:     lda     ptr1
        eor     #$FF
        clc
        adc     #$01
        sta     ptr1
        lda     ptr1+1
        eor     #$FF
        adc     #$00
        sta     ptr1+1
        jmp     utoa

;
; utoa
;

_utoa:  jsr     dopop           ; pop the arguments

; Convert to string by dividing and push the result onto the stack

utoa:   lda     #$00
        pha                     ; sentinel

; Divide ptr1/ptr4 -> ptr1, remainder in a

L5:     jsr     udiv16by8
        tay                     ; get remainder into y
        lda     __hextab,y      ; get hex character
        pha                     ; save char value on stack

        lda     ptr1
        ora     ptr1+1
        bne     L5

; Get the characters from the stack into the string

        ldy     #0
L9:     pla
        sta     (ptr2),y
        beq     L10             ; jump if sentinel
        iny
        bne     L9              ; jump always

; Done! Return the target string

L10:    lda     ptr3
        ldx     ptr3+1
        rts














