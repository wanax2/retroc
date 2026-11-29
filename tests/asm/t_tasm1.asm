; TASM (MASM mode) features: LOCALS, ARG/LOCAL/USES, multiple PUSH, far procedures in another segment,
; AT segments, COMMENT, numeric formats, operators, JUMPS
        DOSSEG
        MODEL SMALL, C
        LOCALS
        P186
        JUMPS
        STACK 400h

COMMENT ~
  This block is ignored
  mov ax, bx  ~

bios    segment at 40h
        org 10h
equipw  dw ?
bios    ends

        DATASEG
nums    dw 1010b, 17q, 0FFh, 100d, 12t
wstr    dw 'AB'
neg1    dw -1
bytes   db 3 dup (1, 2 dup (7))
blen    = $ - bytes
fl      dq 1.0
farval  dw 0
two     label word
twob    db 34h, 12h
msgok   db 'ok', 13, 10, '$'

        CODESEG
        extrn farproc:far
start:  STARTUPCODE
        mov ax, nums
        call pn
        mov ax, nums+2
        call pn
        mov ax, nums+4
        call pn
        mov ax, nums+6
        call pn
        mov ax, nums+8
        call pn
        mov ax, wstr
        call pn
        mov ax, neg1
        call pn
        mov ax, blen
        call pn
        mov al, bytes+4
        cbw
        call pn
        mov ax, two
        call pn
        mov ax, (1234h shr 4) and 0FFh
        call pn
        mov ax, not 0FFF0h
        call pn
        mov ax, high 1234h
        call pn
        mov ax, low 1234h
        call pn
        mov ax, type nums
        call pn
        mov ax, length bytes
        call pn
        mov ax, size nums
        call pn
        mov ax, word ptr fl+6
        call pn
        mov ax, 7 mod 3
        call pn
        mov ax, -5 + 8
        call pn
        mov ax, (3 eq 3) and 1
        call pn
        ; @@ local labels are scoped between ordinary labels
        mov cx, 4
        xor ax, ax
@@lp:   add ax, cx
        loop @@lp
        call pn
second: mov cx, 2
@@lp:   inc ax
        loop @@lp
        call pn
        ; procedure with ARG / LOCAL / USES (C calling convention)
        push 3
        push 9
        call sumsq
        add sp, 4
        call pn
        ; far procedure in another code segment
        mov ax, 5
        call farproc
        call pn
        ; AT segment: read the BIOS equipment word through ES
        push es
        mov ax, bios
        mov es, ax
        assume es:bios
        mov ax, equipw
        assume es:nothing
        pop es
        mov ax, offset equipw
        call pn
        ; multiple registers in one PUSH / POP
        mov bx, 11
        mov cx, 22
        push bx cx
        pop bx cx
        mov ax, bx
        call pn
        ; a conditional jump that JUMPS extends
        cmp ax, 22
        je @@far
        mov ax, 999
        call pn
        db 150 dup (90h)
@@far:  mov dx, offset msgok
        mov ah, 9
        int 21h
        EXITCODE 0

sumsq   proc
        arg a:word, b:word
        local t:word
        uses bx
        mov ax, a
        mul ax
        mov t, ax
        mov ax, b
        mul ax
        add ax, t
        mov bx, 77
        ret
sumsq   endp

pn      proc
        push ax bx cx dx
        mov bx, 10
        xor cx, cx
@@1:    xor dx, dx
        div bx
        push dx
        inc cx
        or ax, ax
        jnz @@1
@@2:    pop dx
        add dl, '0'
        mov ah, 2
        int 21h
        loop @@2
        mov dl, ' '
        int 21h
        pop dx cx bx ax
        ret
pn      endp

othercode segment word public 'CODE'
        assume cs:othercode
farproc proc far
        add ax, ax
        call nearhelper
        ret
farproc endp
nearhelper proc near
        inc ax
        ret
nearhelper endp
othercode ends
        public farproc
        end start
