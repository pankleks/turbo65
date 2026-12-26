;
; Oliver Schmidt, 2013-05-16
; Krzysztof Heim, 2026-12-26: changed for sim816
;
; This module supplies a header used by sim816, the one of sim65 with another CPU.
;

        .export         __EXEHDR__ : absolute = 1       ; Linker referenced
        .importzp       c_sp
        .import         __MAIN_START__
        .import         startup

        .segment        "EXEHDR"

        .byte   $73, $69, $6D, $36, $35        ; 'sim65'
        .byte   2                              ; header version
        .byte   3                              ; 65816
        .byte   c_sp                           ; c_sp address
        .addr   __MAIN_START__                 ; load address
        .addr   startup                        ; reset address
