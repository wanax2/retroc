; sumasm.asm - an assembler function called from C (see mixed.c)
        .MODEL  small, C
        .CODE
        PUBLIC  sum_array
; int sum_array(int *a, int n)
sum_array PROC  USES si, a:WORD, n:WORD
        xor     ax, ax
        mov     si, a
        mov     cx, n
        jcxz    done
next:   add     ax, [si]
        add     si, 2
        loop    next
done:   ret
sum_array ENDP
        END
