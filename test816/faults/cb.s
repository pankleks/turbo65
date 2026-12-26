; void call_it(void (*f)(void)): calls f, the usual 6502 way without an indirect jump
        .export _call_it
        .code
_call_it:
        sta     vec+1
        stx     vec+2
vec:    jsr     $FFFF
        rts
