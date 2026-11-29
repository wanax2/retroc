; library module 1
        .MODEL small, C
        .CODE
        PUBLIC libsum
libsum  PROC a:WORD, b:WORD
        mov ax, a
        add ax, b
        ret
libsum  ENDP
        END
