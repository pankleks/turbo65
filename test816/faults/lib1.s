; program-info: plain
        .export _malloc
        .import _count, _pool
_malloc:jsr     _count
        lda     #<_pool
        ldx     #>_pool
        rts
