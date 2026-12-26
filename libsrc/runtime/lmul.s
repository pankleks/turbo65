;
; Ullrich von Bassewitz, 13.08.1998
; Krzysztof Heim, 2026-12-26
;
; CC65 runtime: multiplication for long (unsigned) ints
;

        .export         tosumul0ax, tosumuleax, tosmul0ax, tosmuleax
        .import         addysp1, umul16x16r32m
        .importzp       c_sp, sreg, tmp1, tmp2, tmp3, tmp4, ptr1, ptr3, ptr4

tosmul0ax:
tosumul0ax:
.if .cap(CPU_HAS_STZ)
        stz     sreg
        stz     sreg+1
.else
        ldy     #$00
        sty     sreg
        sty     sreg+1
.endif

tosmuleax:
tosumuleax:
        sta     ptr1
        stx     ptr1+1          ; op2 now in ptr1/sreg
        ldy     #3
        lda     (c_sp),y
        sta     ptr4+1
        dey
        lda     (c_sp),y
        sta     ptr4
        dey
        lda     (c_sp),y
        sta     ptr3+1
        dey                     ; op1 in ptr3/ptr4
.if .cap(CPU_HAS_ZPIND)
        lda     (c_sp)
.else
        lda     (c_sp),y
.endif
        sta     ptr3
        sty     tmp3            ; The sum of the high words
        sty     tmp4
        ldy     #3
        jsr     addysp1         ; Drop TOS

; The high word needs the low words of op2 low * op1 high, op1 low * op2 high

        lda     ptr1
        ldx     ptr1+1
        jsr     high
        lda     sreg
        sta     ptr4
        lda     sreg+1
        sta     ptr4+1
        lda     ptr3
        ldx     ptr3+1
        jsr     high

; .. and the high word of low * low

        jsr     umul16x16r32m   ; (doesn't change tmp3/tmp4)
        tay
        clc
        lda     sreg
        adc     tmp3
        sta     sreg
        lda     sreg+1
        adc     tmp4
        sta     sreg+1
        tya
        rts

; tmp3/tmp4 += .AX * ptr4. Changes ptr4, tmp1, tmp2. ptr4 is often zero or -1

high:   sta     tmp1
        stx     tmp2
        lda     ptr4
        and     ptr4+1
        cmp     #$FF
        beq     @minus
@L0:    lda     ptr4
        ora     ptr4+1
        beq     @done
        lsr     ptr4+1
        ror     ptr4
        bcc     @L1
        clc
        lda     tmp1
        adc     tmp3
        sta     tmp3
        lda     tmp2
        adc     tmp4
        sta     tmp4
@L1:    asl     tmp1
        rol     tmp2
        jmp     @L0

@minus: lda     tmp3            ; (the carry is set)
        sbc     tmp1
        sta     tmp3
        lda     tmp4
        sbc     tmp2
        sta     tmp4
@done:  rts
