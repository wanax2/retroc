; library module 2 (not used by l_main.c: must not be linked)
        .MODEL small, C
        .DATA
        PUBLIC libtable
libtable dw 1, 2, 3
        .CODE
        PUBLIC libmax
libmax  PROC a:WORD, b:WORD
        mov ax, a
        cmp ax, b
        jge @F
        mov ax, b
@@:     ret
libmax  ENDP
        END
