; n8mul.s - cc65 runtime, 65816: A = A * X
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; Changes only A, X, Y, ptr3 and ptr4.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8mul
        .import         n8mul8
        .importzp       ptr3, ptr4
.code
n8mul:  cpx     #$0100
        bcc     @x
        cmp     #$0100
        bcc     @a
        cmp     #$FF01                  ; a small negative number: change both signs
        bcs     @neg
        cpx     #$FF01
        bcs     @swap
        dex
        stx     ptr4                    ; one less: the carry is set when it is added
        ldy     #4                      ; 4 bits in a round
        bra     @go
@swap:  tay
        txa
        tyx
@neg:   dec     a
        eor     #$FFFF
        tay
        txa
        eor     #$FFFF                  ; (one less than -X)
        tax
        tya
        bra     @b
@x:     cmp     #$0100
        bcs     @1
        jmp     n8mul8
@1:     tay
        txa
        tyx
@a:     dex
@b:     stx     ptr4
        ldy     #2                      ; the factor in A has 8 bits
        cmp     #$0010
        bcs     @2
        dey                             ; or 4
        asl     a
        asl     a
        asl     a
        asl     a
@2:     xba
@go:    sta     ptr3
        tdc
@3:
        .repeat 4
        asl     a
        asl     ptr3
        bcc     :+
        adc     ptr4
:
        .endrepeat
        dey
        bne     @3
        rts
