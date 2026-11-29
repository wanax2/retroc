; assembler half of m_mix1.c - the memory model comes from the command line (-DMDL=...)
        .MODEL MDL, C
        .DATA
        PUBLIC asmvar, asmmsg
        EXTRN cglobal:WORD       ; declared in the data segment so DS addresses it
asmvar  dw 1234
asmmsg  db 'from asm', 0
        .CODE
        EXTRN ctwice:PROC
        PUBLIC asmadd, asmmul, asmcallback, asmfill

asmadd  PROC a:WORD, b:WORD
        mov ax, a
        add ax, b
        ret
asmadd  ENDP

asmmul  PROC a:WORD, b:WORD
        mov ax, a
        imul b
        ret
asmmul  ENDP

; return ctwice(x) + asmvar + cglobal
asmcallback PROC USES si, x:WORD
        push x
        call ctwice
        add sp, 2
        mov si, ax
        mov ax, asmvar
        add si, ax
IF @DataSize
        mov ax, SEG cglobal
        push es
        mov es, ax
        add si, es:cglobal
        pop es
ELSE
        add si, cglobal
ENDIF
        mov ax, si
        ret
asmcallback ENDP

asmfill PROC USES di es, p:FAR PTR, n:WORD, fillc:WORD
        les di, p
        mov cx, n
        mov al, byte ptr fillc
        cld
        rep stosb
        ret
asmfill ENDP
        END
