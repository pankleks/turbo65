; n8ldivide.s - cc65 runtime, 65816: long division without signs: ptr1, ptr2 / ptr3, ptr4
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).
; The quotient goes to ptr1, ptr2, the remainder to regsave and regsave+2.

        .p816
        .smart  off
        .a16
        .i16
        .export         n8ldivide
        .import         n8div8
        .importzp       ptr1, ptr2, ptr3, ptr4, regsave
.code
n8ldivide:
        lda     ptr4
        beq     small

; by a number of more than 16 bits: the quotient has only 16 bits, the high word is a remainder already
        lda     ptr1
        cmp     ptr3
        lda     ptr2
        sta     regsave
        sbc     ptr4
        bcc     @0
        ldy     #16
        lda     ptr4
        cmp     #$0100
        tdc
        bcc     @1
        ldy     #8                      ; or 8 bits, and the three high bytes
        lda     ptr1+1
        sta     regsave
        lda     ptr1
        xba
        and     #$FF00
        sta     ptr1
        lda     ptr2+1
        and     #$00FF
@1:     stz     ptr2
        clc
@2:     rol     ptr1
        rol     regsave
        rol     a
        cmp     ptr4
        bcc     @4
        bne     @3
        ldx     regsave
        cpx     ptr3
        bcc     @4
@3:     tax
        lda     regsave
        sbc     ptr3
        sta     regsave
        txa
        sbc     ptr4
@4:     dey
        bne     @2
        rol     ptr1
        sta     regsave+2
        rts
@0:     lda     ptr1                    ; the number is smaller
        sta     regsave
        lda     ptr2
        sta     regsave+2
        stz     ptr1
        stz     ptr2
        rts

small:  stz     regsave+2
        lda     ptr3
        cmp     #$0100
        bcs     word

; by a byte: a byte of the number after the other, the high ones first
        xba
        dec     a
        sta     ptr4
        ldx     #1
        lda     ptr2
        cmp     ptr3
        stz     ptr2
        bcc     @1                      ; the high word of the quotient is 0
        sta     ptr2
        ldx     #3
        tdc
@1:     xba
@2:     sep     #$20
        lda     ptr1,x                  ; the remainder is in the high byte of A
        rep     #$20
        jsr     n8div8
        sep     #$20
        sta     ptr1,x
        rep     #$20
        dex
        bpl     @2
        xba
        and     #$00FF
        sta     regsave
        rts

; by 256 to 65535: the high word first, its remainder goes on with the low word
word:   lda     ptr2
        beq     @1
        cmp     ptr3
        bcc     @2
        ldx     #ptr2
        jsr     half
        bra     @3
@1:     ldx     #ptr1
        jsr     half
        bra     @4
@2:     stz     ptr2
@3:     ldx     #ptr1
        ldy     #8
        jsr     steps
@4:     sta     regsave
        rts

; the word at X / ptr3: the quotient has only 8 bits, the high byte is a remainder already
half:   lda     0,x
        cmp     ptr3
        bcc     less
        xba
        tay
        and     #$FF00
        sta     0,x
        tya
        and     #$00FF
        ldy     #4

; twice Y bits: A and the word at X / ptr3, the quotient goes to the word, the remainder to A
steps:  clc
@1:
        .repeat 2
        rol     0,x                     ; the last bit of the quotient, the next one of the number
        rol     a
        bcs     :+
        cmp     ptr3
        bcc     :++
:       sbc     ptr3
        sec
:
        .endrepeat
        dey
        bne     @1
        rol     0,x
        rts
less:   stz     0,x                     ; the number is smaller
        rts
