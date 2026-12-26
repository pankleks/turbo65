; n8smull.s - cc65 runtime, 65816: A, X (high) = A * X, two numbers of 16 bits
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y and tmp1 to tmp4.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8smull, n8umull
        .importzp       tmp1, tmp3
.code
n8smull:sta     tmp1
        txy
        bpl     @1
        txa
        eor     #$FFFF
        tax
        inx
@1:     tya
        eor     tmp1
        php                             ; N: the sign of the product
        lda     tmp1
        bpl     @2
        eor     #$FFFF
        inc     a
@2:     plp
        bpl     n8umull
        jsr     n8umull
        eor     #$FFFF
        clc
        adc     #1
        tay
        txa
        eor     #$FFFF
        adc     #0
        tax
        tya
        rts

n8umull:ldy     #4                      ; 4 bits in a round
        cpx     #$0100
        bcc     @x
        cmp     #$0100
        bcs     @go
        bra     @byte
@x:     tay
        beq     @0                      ; (one less than 0 would not do)
        txa                             ; the factor in A is the short one
        tyx
@byte:  ldy     #2
@go:    dex
        stx     tmp3                    ; one less: the carry is set when it is added
        tyx
        lsr     a
        sta     tmp1
        tdc
@3:
        .repeat 4
        bcc     :+
        adc     tmp3
:       ror     a                       ; the product comes in where the factor goes out
        ror     tmp1
        .endrepeat
        dey
        bne     @3
        cpx     #4
        bne     @8
        tax
        lda     tmp1
        rts
@0:     tax
        rts
@8:     sta     tmp3                    ; 24 bits from tmp1+1 on
        lda     tmp3+1
        and     #$00FF
        tax
        lda     tmp1+1
        rts
