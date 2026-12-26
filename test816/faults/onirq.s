; onirq.s - an interrupt that calls a C function. sim816 --irq makes the interrupts.
;   void __fastcall__ on_irq (void (*fn) (void));         from now on
;   void off_irq (void);
        .p816
        .smart  off
        .export         _on_irq, _off_irq
        .import         jmpvec
        .include        "zeropage.inc"
; (It does not say what it does with .fopt: so it may do everything.)

VECTOR  = $FFEE                         ; IRQ in native mode

        .segment "BSS"
handler:.res    2
zpsave: .res    zpsavespace
stack:  .res    600

        .segment "CODE"
        .a8
        .i8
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

irq:    rep     #$30
        .a16
        .i16
        pha
        phx
        phy
        phb
        cld
        sep     #$30
        .a8
        .i8
        lda     #0
        pha
        plb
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
        plb
        rep     #$30
        ply
        plx
        pla
        rti
@go:    jmp     (handler)
