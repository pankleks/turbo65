;
; Krzysztof Heim, 2026-12-26
;
; IRQ handling (sim816 version). A simple handler for the native mode of the
; 65816: it can be copied for other targets.
;

        .export         initirq, doneirq
        .import         callirq

        .p816
        .smart          off

NativeIRQ       = $FFEE                 ; The vector (RAM here)

; ------------------------------------------------------------------------

.segment        "ONCE"

initirq:
        lda     #<IRQStub
        ldx     #>IRQStub
        sta     NativeIRQ
        stx     NativeIRQ+1
        cli
        rts

; ------------------------------------------------------------------------

.code

doneirq:
        sei
        rts

; ------------------------------------------------------------------------

.segment        "LOWCODE"

IRQStub:
        rep     #$30                    ; All 16 bits: the interrupted code may
        .a16                            ; use them
        .i16
        pha
        phx
        phy
        sep     #$30                    ; The library has 8-bit code
        .a8
        .i8
        cld
        jsr     callirq                 ; Call the functions
        rep     #$30
        ply
        plx
        pla
        rti                             ; Restores the sizes of the registers
