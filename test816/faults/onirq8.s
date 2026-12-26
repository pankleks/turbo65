; onirq8.s - as onirq.s for the 8-bit CPUs. sim65 --irq-random makes the interrupts.
;   void __fastcall__ on_irq (void (*fn) (void));         from now on
;   void off_irq (void);
        .export         _on_irq, _off_irq
        .import         jmpvec
        .include        "zeropage.inc"

VECTOR  = $FFFE

        .segment "BSS"
handler:.res    2
zpsave: .res    zpsavespace
stack:  .res    600

        .segment "CODE"
_on_irq:sei
        sta     handler
        stx     handler+1
        lda     #<irq
        sta     VECTOR
        lda     #>irq
        sta     VECTOR+1
        cli
        rts
_off_irq:
        sei
        rts

irq:    pha
        txa
        pha
        tya
        pha
        cld
        ldx     #zpsavespace-1
@save:  lda     c_sp,x
        sta     zpsave,x
        dex
        bpl     @save
        lda     jmpvec+1
        pha
        lda     jmpvec+2
        pha
        lda     #<(stack+600)
        sta     c_sp
        lda     #>(stack+600)
        sta     c_sp+1
        jsr     @go
        pla
        sta     jmpvec+2
        pla
        sta     jmpvec+1
        ldx     #zpsavespace-1
@rest:  lda     zpsave,x
        sta     c_sp,x
        dex
        bpl     @rest
        pla
        tay
        pla
        tax
        pla
        rti
@go:    lda     handler+1               ; (JMP (handler) is wrong on a 6502 if it lies at the end of a page)
        pha
        lda     handler
        pha
        php
        rti
