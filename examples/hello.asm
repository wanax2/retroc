; hello.asm - a TASM/MASM-style DOS program
; build:  rcc hello.asm        (or open it in rcide and press Ctrl+F9)
        .MODEL  small
        .STACK  200h
        .DATA
msg     DB      'Hello from assembler!', 13, 10, '$'
        .CODE
start:  mov     ax, @data
        mov     ds, ax
        mov     cx, 3
again:  mov     dx, OFFSET msg
        mov     ah, 9
        int     21h
        loop    again
        mov     ax, 4C00h
        int     21h
        END     start
