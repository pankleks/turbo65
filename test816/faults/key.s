        .export _run
        .import _on_key, pushax
_run:   lda #3
        ldx #0
        jsr pushax
        lda #4
        ldx #0
        jmp _on_key
