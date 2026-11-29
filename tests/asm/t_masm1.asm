; assembler feature test: macros, conditionals, structures, records, procedures
        .model small
        .stack 200h

point   struc
px      dw ?
py      dw 5
pname   db 'abc'
point   ends

flags   record f_hi:4, f_mid:3=5, f_lo:1

COUNT   equ 5
TEXTM   equ <mov ax,>
var     = 10
var     = var + 2

print   macro str
        local skip, msg
        jmp skip
msg     db str, 13, 10, '$'
skip:   mov dx, offset msg
        push ds
        push cs
        pop ds
        mov ah, 9
        int 21h
        pop ds
        endm

pnum    macro val
        mov ax, val
        call printnum
        endm

        .data
p1      point <1, 2, 'xyz'>
p2      point <>
parr    point 3 dup (<7, 8>)
rv      flags <3, , 1>
table   label word
        irp x, <10, 20, 30>
        dw x*2
        endm
tlen    = ($ - table) / 2
chars   label byte
        irpc c, HELLO
        db '&c'
        endm
        db 0
sq      label word
i       = 1
        rept 4
        dw i*i
i       = i + 1
        endm
w32     dd 12345678h
msgend  db 'done$'

        .code
start:  mov ax, @data
        mov ds, ax
        print 'Macros and structures'
        pnum p1.px
        pnum p1.point.py
        pnum p2.py
        mov bx, offset parr
        pnum [bx + (type point) + point.py]
        pnum <size point>
        pnum <type point>
        pnum <length parr>
        pnum point.py
        mov al, p1.pname+1
        xor ah, ah
        call printnum
        mov al, rv
        xor ah, ah
        call printnum
        pnum <mask f_mid>
        pnum <width f_mid>
        pnum f_lo
        pnum tlen
        pnum table+4
        mov al, chars+1
        xor ah, ah
        call printnum
        pnum sq+6
        pnum <word ptr w32+2>
        pnum var
if COUNT gt 3
        pnum 1
else
        pnum 0
endif
ifdef UNDEFINED_THING
        pnum 99
elseif var eq 12
        pnum 12
endif
ifb <>
        pnum 7
endif
ifidni <abc>, <ABC>
        pnum 8
endif
        TEXTM 42
        call printnum
        ; jumps forward and backward, extended conditional jump
        mov cx, 3
        xor ax, ax
@@:     add ax, 2
        loop @B
        call printnum
        cmp ax, 6
        je @F
        pnum 999
@@:     mov ax, 3
        cmp ax, 3
        jne far_away
        pnum 111
        jmp done
        db 200 dup (90h)
far_away:
        pnum 222
done:   mov ax, 7
        mov bx, 3
        push bx
        push ax
        call addproc
        add sp, 4
        call printnum
        mov dx, offset msgend
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

addproc proc near C uses bx, a1:word, a2:word
        local tmp:word
        mov ax, a1
        mov tmp, ax
        mov ax, a2
        add ax, tmp
        mov bx, 1000
        ret
addproc endp

; print AX as unsigned decimal followed by a space
printnum proc near
        push ax
        push bx
        push cx
        push dx
        mov bx, 10
        xor cx, cx
pn1:    xor dx, dx
        div bx
        push dx
        inc cx
        or ax, ax
        jnz pn1
pn2:    pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop pn2
        mov dl, ' '
        mov ah, 2
        int 21h
        pop dx
        pop cx
        pop bx
        pop ax
        ret
printnum endp
        end start
