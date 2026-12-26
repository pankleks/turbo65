; n8udiv.s - cc65 runtime, 65816: A = A / X or A % X without signs
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y, ptr3, ptr4 and tmp1, tmp2.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8udiv, n8umod, n8divide
        .import         n8div8
        .importzp       ptr3, ptr4, tmp1
.code
n8udiv: jsr     n8divide
        lda     ptr3
        rts

; A / X, the quotient in ptr3, the remainder in A
n8umod:
n8divide:
        sta     ptr3
        stx     ptr4
        cmp     ptr4
        bcc     @0
        cpx     #$0100
        bcc     @byte

; by 256 or more: the quotient has only 8 bits, the high byte is a remainder already
        lda     ptr3
        xba
        tax
        and     #$FF00
        sta     ptr3
        txa
        and     #$00FF
        ldy     #4
        clc
@2:
        .repeat 2
        rol     ptr3                    ; the last bit of the quotient, the next one of the number
        rol     a
        cmp     ptr4
        bcc     :+
        sbc     ptr4
:
        .endrepeat
        dey
        bne     @2
        rol     ptr3
        rts

@0:     stz     ptr3
        rts

@byte:  txa
        xba
        sta     ptr4
        lda     ptr3
        cmp     ptr4
        dec     ptr4
        stz     tmp1
        bcc     @3                      ; the quotient has only 8 bits
        xba                             ; the high byte first
        and     #$00FF
        jsr     n8div8
        sta     tmp1
        sep     #$20
        lda     ptr3                    ; its remainder and the low byte
        rep     #$20
@3:     jsr     n8div8
        sep     #$20
        sta     ptr3
        lda     tmp1
        sta     ptr3+1
        rep     #$20
        xba
        and     #$00FF
        rts
