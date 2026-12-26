; n8run.s - cc65 runtime, 65816: C stack, results, conversions
; Native mode, A, X, Y with 16 bits before and after, if nothing else is said. Called by the compiler's code (cc65 --cpu 65816).

        .p816
        .smart  off
        .a16
        .i16
        .export         n8push, n8push1, n8push2, n8room2, n8room3, n8room4, n8room5, n8room6, n8room7, n8room8, n8subsp, n8addsp, n8leave, n8leave0, n8ret, n8enterv, n8leavev, n8sext
        .importzp       c_sp
.code

; A to the C stack; A, X, Y stay
n8push: dec     c_sp
        dec     c_sp
        sta     (c_sp)
        rts

; the low byte of A to the C stack; A, X, Y stay
n8push1:dec     c_sp
        sep     #$20
        sta     (c_sp)
        rep     #$20
        rts

; A, then X to the C stack; A, X, Y stay
n8push2:jsr     n8push
        pha
        txa
        jsr     n8push
        pla
        rts

; room for arguments of 2 to 8 bytes on the C stack: A, X = c_sp; Y stays
n8room2:lda     #$FFFE
        bra     room
n8room3:lda     #$FFFD
        bra     room
n8room5:lda     #$FFFB
        bra     room
n8room6:lda     #$FFFA
        bra     room
n8room7:lda     #$FFF9
        bra     room
n8room8:lda     #$FFF8
        bra     room
n8room4:lda     #$FFFC
room:   clc
        adc     c_sp
        sta     c_sp
        tax
        rts

; room for Y bytes on the C stack; A, X, Y stay
n8subsp:pha
        tya
        eor     #$FFFF
        sec
        bra     add

; drop Y bytes; A, X, Y stay
n8addsp:pha
        tya
        clc
add:    adc     c_sp
        sta     c_sp
        pla
        rts

; the end of a function with cc65's rules: drop Y bytes; the result from A (16 bits) to A and X (8 bits each)
n8leave:pha
        tya
        clc
        adc     c_sp
        sta     c_sp
        pla
n8ret:  sep     #$30
        xba
        tax
        xba
        rts

; the same without a result
n8leave0:
        tya
        clc
        adc     c_sp
        sta     c_sp
        sep     #$30
        rts

; the begin of a variadic function (8 bits): Y = the bytes of its parameters, kept on the C stack
n8enterv:
        rep     #$30
        dec     c_sp
        sep     #$20
        tya
        sta     (c_sp)
        rep     #$20
        rts

; and its end: drop Y bytes and the parameters
n8leavev:
        pha
        tya
        clc
        adc     c_sp
        sta     c_sp
        lda     (c_sp)
        and     #$00FF
        sec
        adc     c_sp
        sta     c_sp
        pla
        bra     n8ret

; the low byte of A, a signed char, to an int; N and Z are right
n8sext: and     #$00FF
        eor     #$0080
        sec
        sbc     #$0080
        rts
