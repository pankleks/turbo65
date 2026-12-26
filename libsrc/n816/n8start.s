;
; Krzysztof Heim, 2026-12-26
;
; 65816 runtime: C code runs in native mode. The compiler imports __N8NATIVE__
; into each file that it writes. The constructor here switches to the native mode
; before main() is called, so the start-up code of a target needn't know about it.
; The destructor goes back to the emulation mode, for those that return to a
; monitor.
;
; Start-up code that does it itself exports __N8NATIVE__, and this module isn't
; linked.
;

        .p816
        .smart          off
        .export         __N8NATIVE__ : absolute = 1
        .constructor    n8native, 32
        .destructor     n8emulation, 1

        .segment        "ONCE"

n8native:
        clc
        xce                             ; (A, X and Y keep 8 bits)
        rts

        .code

n8emulation:
        sec
        xce                             ; (the stack pointer: $01xx)
        rts
