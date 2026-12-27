; program-info: interrupt
        .p816
        .smart  off
        .export _nmi_stub
        .import _on_nmi
        .include "zeropage.inc"
        .bss
save:   .res zpsavespace
        .code
        .a8
        .i8
_nmi_stub:   rep #$30
        .a16
        .i16
        pha
        phx
        phy
        sep #$30
        .a8
        .i8
        ldx #zpsavespace-1
sv:     lda c_sp,x
        sta save,x
        dex
        bpl sv
        jsr _on_nmi
        ldx #zpsavespace-1
rs:     lda save,x
        sta c_sp,x
        dex
        bpl rs
        rep #$30
        .a16
        .i16
        ply
        plx
        pla
        rti
