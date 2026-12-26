;
; Ullrich von Bassewitz, 15.09.2000
;
; int memcmp (const void* p1, const void* p2, size_t count);
;

        .export         _memcmp
        .import         popax, popptr1, return0
        .importzp       ptr1, ptr2, ptr3

_memcmp:
        sta     ptr3            ; Save count
        stx     ptr3+1
        jsr     popax           ; Get p2
        sta     ptr2
        stx     ptr2+1
        jsr     popptr1         ; Get p1, Y is 0 then

; Whole pages

        ldx     ptr3+1
        beq     Rest
Page:   lda     (ptr1),y
        cmp     (ptr2),y
        bne     NotEqual
        iny
        bne     Page
        inc     ptr1+1
        inc     ptr2+1
        dex
        bne     Page

; The rest

Rest:   ldx     ptr3
        beq     Equal
Comp:   lda     (ptr1),y
        cmp     (ptr2),y
        bne     NotEqual
        iny
        dex
        bne     Comp
Equal:  jmp     return0         ; Count is zero, areas are identical

NotEqual:
        bcs     Greater
        ldx     #$FF            ; Make result negative
        rts

Greater:
        ldx     #$01            ; Make result positive
        rts
