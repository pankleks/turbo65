;
; Ullrich von Bassewitz, 17.08.1998
; Christian Krueger, 11-Mar-2017, added 65SC02 optimization
;
; CC65 runtime: division for long unsigned ints
;

        .export         tosudiv0ax, tosudiveax, getlop, udiv32
        .import         addysp1, udiv32by8
        .importzp       c_sp, sreg, tmp3, tmp4, ptr1, ptr2, ptr3, ptr4

tosudiv0ax:
.if .cap(CPU_HAS_STZ)
        stz     sreg
        stz     sreg+1
.else
        ldy     #$00
        sty     sreg
        sty     sreg+1
.endif

tosudiveax:
        jsr     getlop          ; Get the parameters
        jsr     udiv32          ; Do the division
        lda     ptr1            ; Result is in ptr1:sreg
        ldx     ptr1+1
        rts

; Pop the parameters for the long division and put it into the relevant
; memory cells. Called from the signed divisions also.

getlop: sta     ptr3            ; Put right operand in place
        stx     ptr3+1
        lda     sreg
        sta     ptr4
        lda     sreg+1
        sta     ptr4+1

.if .cap(CPU_HAS_ZPIND)
        lda     (c_sp)
        ldy     #1
.else
        ldy     #0              ; Put left operand in place
        lda     (c_sp),y
        iny
.endif
        sta     ptr1
        lda     (c_sp),y
        sta     ptr1+1
        iny
        lda     (c_sp),y
        sta     sreg
        iny
        lda     (c_sp),y
        sta     sreg+1
        jmp     addysp1         ; Drop parameters

; Do (ptr1:sreg) / (ptr3:ptr4) --> (ptr1:sreg), remainder in (ptr2:tmp3:tmp4)
; This is also the entry point for the signed division

udiv32: lda     #0
        sta     ptr2
        sta     ptr2+1
        sta     tmp3
        sta     tmp4
        lda     ptr4+1
        ora     ptr4
        ora     ptr3+1
        bne     long
        jsr     udiv32by8       ; The divisor has only 8 bits
        sta     ptr2
        rts

; Whole bytes go to the remainder, as long as it stays below the divisor

long:   lda     #32
L0:     tay                     ; Bits left

        lda     sreg+1
        cmp     ptr3
        lda     ptr2
        sbc     ptr3+1
        lda     ptr2+1
        sbc     ptr4
        lda     tmp3
        sbc     ptr4+1
        bcs     bits

        lda     tmp3
        sta     tmp4
        lda     ptr2+1
        sta     tmp3
        lda     ptr2
        sta     ptr2+1
        lda     sreg+1
        sta     ptr2
        lda     sreg
        sta     sreg+1
        lda     ptr1+1
        sta     sreg
        lda     ptr1
        sta     ptr1+1
        lda     #0
        sta     ptr1
        tya
        sbc     #7              ; Minus 8, since the carry is clear
        bne     L0
        rts                     ; lhs was smaller than rhs

; Then bit after bit

bits:   lda     ptr2
L1:     asl     ptr1
        rol     ptr1+1
        rol     sreg
        rol     sreg+1
        rol     a
        rol     ptr2+1
        rol     tmp3
        rol     tmp4

; Do a subtraction. we do not have enough space to store the intermediate
; result, so we may have to do the subtraction twice.

        tax
        cmp     ptr3
        lda     ptr2+1
        sbc     ptr3+1
        lda     tmp3
        sbc     ptr4
        lda     tmp4
        sbc     ptr4+1
        bcc     L3

; Overflow, do the subtraction again, this time store the result

        sta     tmp4            ; We have the high byte already
        txa
        sbc     ptr3            ; byte 0
        tax
        lda     ptr2+1
        sbc     ptr3+1
        sta     ptr2+1          ; byte 1
        lda     tmp3
        sbc     ptr4
        sta     tmp3            ; byte 2
        inc     ptr1            ; Set result bit

L3:     txa
        dey
        bne     L1
        sta     ptr2
        rts
