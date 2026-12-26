;
; Ullrich von Bassewitz, 31.05.1998
;
; int strcmp (const char* s1, const char* s2);
;

        .export         _strcmp
        .import         popptr1
        .importzp       ptr1, ptr2

_strcmp:
        sta     ptr2            ; Save s2
        stx     ptr2+1
        jsr     popptr1         ; Get s1
        ;ldy     #0             ; Y=0 guaranteed by popptr1

loop:   lda     (ptr1),y
        beq     L4              ; end of the first string?
        cmp     (ptr2),y
        bne     L1
        iny
        bne     loop
        inc     ptr1+1
        inc     ptr2+1
        bne     loop

L4:     cmp     (ptr2),y        ; end of the other one as well?
        bne     L1
        tax                     ; equal: 0
        rts

L1:     bcs     L2
        ldx     #$FF
        rts

L2:     ldx     #$01
L3:     rts
