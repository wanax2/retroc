; exercise the Turbo C helper routines (lib/tchelp.asm) the way TC-compiled code calls them
        .model small
        .186
        .stack 200h
        extrn N_LXMUL@:near, N_LDIV@:near, N_LMOD@:near, N_LUDIV@:near, N_LXLSH@:near, N_LXRSH@:near, N_LXURSH@:near
        extrn F_LDIV@:far, F_SCOPY@:far
        .data
src     db 'struct!$'
dst     db 8 dup ('?')
        .code
start:  mov ax, @data
        mov ds, ax
        mov es, ax
        ; 1234 * -567 = -699678
        mov ax, 1234
        xor dx, dx
        mov bx, -567
        mov cx, -1
        call N_LXMUL@
        call pl
        ; -699678 / 100 = -6996, remainder -78
        push -1
        push 100
        push dx
        push ax
        call N_LDIV@
        call pl
        mov ax, 0D2E2h          ; -699678 = FFF5 54E2? compute again below
        mov ax, 1234
        xor dx, dx
        mov bx, -567
        mov cx, -1
        call N_LXMUL@
        push 0
        push 100
        push dx
        push ax
        call N_LMOD@
        call pl
        ; 4000000000 / 3 unsigned = 1333333333
        push 0
        push 3
        push 0EE6Bh
        push 2800h
        call N_LUDIV@
        call pl
        ; far divide 100000 / -7 = -14285
        push -1
        push -7
        push 1
        push 86A0h
        call F_LDIV@
        call pl
        ; shifts
        mov ax, 1
        xor dx, dx
        mov cl, 20
        call N_LXLSH@
        call pl
        mov ax, 0
        mov dx, 8000h
        mov cl, 4
        call N_LXRSH@
        call pl
        mov ax, 0
        mov dx, 8000h
        mov cl, 4
        call N_LXURSH@
        call pl
        ; struct copy
        push ds
        mov ax, offset dst
        push ax
        push ds
        mov ax, offset src
        push ax
        mov cx, 8
        call F_SCOPY@
        mov dx, offset dst
        mov ah, 9
        int 21h
        mov ax, 4C00h
        int 21h

; print DX:AX as a signed long
pl      proc near
        push ax
        push bx
        push cx
        push dx
        push si
        or dx, dx
        jns @@p
        push ax
        push dx
        mov dl, '-'
        mov ah, 2
        int 21h
        pop dx
        pop ax
        neg dx
        neg ax
        sbb dx, 0
@@p:    xor cx, cx
@@d:    ; divide DX:AX by 10
        mov si, ax
        mov ax, dx
        xor dx, dx
        mov bx, 10
        div bx
        xchg ax, si
        div bx
        push dx
        mov dx, si
        inc cx
        mov bx, ax
        or bx, dx
        jnz @@d
@@o:    pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop @@o
        mov dl, ' '
        int 21h
        pop si
        pop dx
        pop cx
        pop bx
        pop ax
        ret
pl      endp
        end start
