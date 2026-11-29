; instruction encoding coverage, compared byte for byte with JWasm (MASM compatible)
        .model tiny
        .286
        .code
        org 100h
start:
        mov ax,bx
        mov al,bl
        mov [bx],ax
        mov [bx+si],al
        mov ax,[bp+di+4]
        mov cx,[bp-200]
        mov dx,[bx+1000h]
        mov ax,var1
        mov var1,ax
        mov al,var2
        mov var2,al
        mov bx,var1
        mov var1,bx
        mov ax,es:[bx]
        mov word ptr [di],1234h
        mov byte ptr [si+3],12h
        mov var1,5
        mov ax,1234h
        mov cl,5
        mov ds,ax
        mov ax,ds
        mov es,var1
        mov var1,es
        mov ax,offset var1
        mov si,offset var2+3
        add ax,bx
        add al,5
        add ax,5
        add ax,500h
        add bx,5
        add bx,500h
        add bx,-3
        add byte ptr [bx],7
        add word ptr [bx],7
        add word ptr [bx],700h
        adc ax,[si]
        sbb [si],dx
        and ax,0FFF0h
        or al,80h
        xor cx,cx
        cmp var1,0
        cmp byte ptr var1,0
        sub sp,10
        test al,1
        test ax,8000h
        test bl,cl
        test [bx],dx
        test byte ptr [bx],4
        inc ax
        inc al
        inc var1
        inc byte ptr [bx]
        dec si
        dec word ptr [bx+2]
        not ax
        neg byte ptr [di]
        mul bx
        imul byte ptr [si]
        div cx
        idiv var1
        imul ax,bx,10
        imul ax,bx,1000
        imul cx,5
        shl ax,1
        shl ax,cl
        shl ax,4
        sar byte ptr [bx],1
        rol var1,cl
        rcr dx,1
        shr bl,3
        push ax
        push es
        push var1
        push 5
        push 1234h
        pop bx
        pop ds
        pop word ptr [bx]
        xchg ax,bx
        xchg bx,ax
        xchg cx,dx
        xchg al,ah
        xchg [bx],cx
        lea si,[bx+di+5]
        lea di,var1
        lds si,dword ptr [bx]
        les di,[bx]
        in al,60h
        in ax,dx
        out 20h,al
        out dx,ax
        int 21h
        int 3
        into
        iret
        ret
        retf
        ret 4
        retf 6
        movsb
        movsw
        rep movsb
        repne scasb
        repe cmpsw
        lodsb
        stosw
        cbw
        cwd
        cld
        std
        cli
        sti
        clc
        stc
        cmc
        nop
        hlt
        pushf
        popf
        lahf
        sahf
        xlat
        aaa
        aas
        daa
        das
        aam
        aad
        pusha
        popa
        enter 10,0
        leave
        lock inc word ptr [bx]
        bound ax,[bx]
        call near ptr sub1
        call bx
        call word ptr [bx]
        call dword ptr [bx]
        call fptr
        jmp bx
        jmp word ptr [si]
        jmp dword ptr [si]
back:   jmp short back
        jmp near ptr back
        je back
        jne back
        jc back
        jcxz back
        loop back
        loopz back
        loopnz back
        jmp back
        call sub1
sub1    proc near
        ret
sub1    endp
var1    dw 1234h
var2    db 56h, 0, 0, 0
fptr    dd 0
        end start
