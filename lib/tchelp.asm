; tchelp.asm - helper routines that Turbo C / Borland C++ compilers call from their .OBJ files.
; RetroC's own code generator does not use them; they let OMF modules compiled by those
; compilers link with the RetroC runtime.  N_ entries are near, F_ (and unprefixed) entries far.

_TEXT   segment byte public 'CODE'
        assume  cs:_TEXT

        public  LXMUL@, F_LXMUL@, N_LXMUL@
        public  LDIV@, F_LDIV@, N_LDIV@, LUDIV@, F_LUDIV@, N_LUDIV@
        public  LMOD@, F_LMOD@, N_LMOD@, LUMOD@, F_LUMOD@, N_LUMOD@
        public  LXLSH@, F_LXLSH@, N_LXLSH@, LXRSH@, F_LXRSH@, N_LXRSH@
        public  LXURSH@, F_LXURSH@, N_LXURSH@
        public  SCOPY@, F_SCOPY@, N_SCOPY@

; ---- DX:AX = DX:AX * CX:BX  (BX, CX destroyed)
mulcore proc near
        push    si
        xchg    si, ax          ; si = low 1
        xchg    ax, dx          ; ax = high 1
        test    ax, ax
        jz      @@m1
        mul     bx              ; high1 * low2
@@m1:   jcxz    @@m2
        xchg    cx, ax
        mul     si              ; high2 * low1
        add     ax, cx
@@m2:   xchg    si, ax
        mul     bx              ; low1 * low2
        add     dx, si
        pop     si
        ret
mulcore endp

N_LXMUL@ proc near
        call    mulcore
        ret
N_LXMUL@ endp

LXMUL@  label far
F_LXMUL@ proc far
        call    mulcore
        ret
F_LXMUL@ endp

; ---- long division: dividend and divisor on the stack (dividend pushed last), callee pops 8 bytes
; mode in CX: 0 signed quotient, 1 unsigned quotient, 2 signed remainder, 3 unsigned remainder
N_LDIV@ proc near
        pop     cx
        push    cs
        push    cx
        jmp     short F_LDIV@
N_LDIV@ endp
N_LUDIV@ proc near
        pop     cx
        push    cs
        push    cx
        jmp     short F_LUDIV@
N_LUDIV@ endp
N_LMOD@ proc near
        pop     cx
        push    cs
        push    cx
        jmp     short F_LMOD@
N_LMOD@ endp
N_LUMOD@ proc near
        pop     cx
        push    cs
        push    cx
        jmp     short F_LUMOD@
N_LUMOD@ endp

LDIV@   label far
F_LDIV@ proc far
        xor     cx, cx
        jmp     short divcommon
F_LDIV@ endp
LUDIV@  label far
F_LUDIV@ proc far
        mov     cx, 1
        jmp     short divcommon
F_LUDIV@ endp
LMOD@   label far
F_LMOD@ proc far
        mov     cx, 2
        jmp     short divcommon
F_LMOD@ endp
LUMOD@  label far
F_LUMOD@ proc far
        mov     cx, 3
F_LUMOD@ endp

divcommon proc far
        push    bp
        push    si
        push    di
        mov     bp, sp
        mov     di, cx                  ; mode
        mov     ax, [bp+10]             ; dividend
        mov     dx, [bp+12]
        mov     bx, [bp+14]             ; divisor
        mov     cx, [bp+16]
        xor     si, si                  ; bit 0: negate result
        test    di, 1
        jnz     @@pos                   ; unsigned
        or      dx, dx
        jns     @@d1
        neg     dx
        neg     ax
        sbb     dx, 0
        xor     si, 1                   ; quotient and remainder take the dividend's sign
        test    di, 2
        jz      @@d1
        or      si, 2                   ; remainder negative
@@d1:   or      cx, cx
        jns     @@pos
        neg     cx
        neg     bx
        sbb     cx, 0
        test    di, 2
        jnz     @@pos                   ; remainder: divisor sign does not matter
        xor     si, 1
@@pos:  ; unsigned DX:AX / CX:BX by shift and subtract
        push    si
        push    di
        mov     si, 0                   ; remainder in DI:SI
        mov     di, 0
        mov     bp, 32
@@loop: shl     ax, 1
        rcl     dx, 1
        rcl     si, 1
        rcl     di, 1
        cmp     di, cx
        jb      @@next
        ja      @@sub
        cmp     si, bx
        jb      @@next
@@sub:  sub     si, bx
        sbb     di, cx
        inc     ax                      ; quotient bit
@@next: dec     bp
        jnz     @@loop
        mov     cx, di                  ; CX:BX = remainder
        mov     bx, si
        pop     di
        pop     si
        test    di, 2
        jz      @@quot
        mov     ax, bx
        mov     dx, cx
        test    si, 2
        jz      @@done
        jmp     short @@neg
@@quot: test    si, 1
        jz      @@done
@@neg:  neg     dx
        neg     ax
        sbb     dx, 0
@@done: pop     di
        pop     si
        pop     bp
        ret     8
divcommon endp

; ---- shifts of DX:AX by CL
N_LXLSH@ proc near
        call    lshcore
        ret
N_LXLSH@ endp
LXLSH@  label far
F_LXLSH@ proc far
        call    lshcore
        ret
F_LXLSH@ endp
lshcore proc near
        and     cl, 31
        jz      @@x
@@l:    shl     ax, 1
        rcl     dx, 1
        dec     cl
        jnz     @@l
@@x:    ret
lshcore endp

N_LXRSH@ proc near
        call    rshcore
        ret
N_LXRSH@ endp
LXRSH@  label far
F_LXRSH@ proc far
        call    rshcore
        ret
F_LXRSH@ endp
rshcore proc near
        and     cl, 31
        jz      @@x
@@l:    sar     dx, 1
        rcr     ax, 1
        dec     cl
        jnz     @@l
@@x:    ret
rshcore endp

N_LXURSH@ proc near
        call    urshcore
        ret
N_LXURSH@ endp
LXURSH@ label far
F_LXURSH@ proc far
        call    urshcore
        ret
F_LXURSH@ endp
urshcore proc near
        and     cl, 31
        jz      @@x
@@l:    shr     dx, 1
        rcr     ax, 1
        dec     cl
        jnz     @@l
@@x:    ret
urshcore endp

; ---- structure copy: far source and destination pointers on the stack, CX = byte count
N_SCOPY@ proc near
        pop     ax
        push    cs
        push    ax
        jmp     short F_SCOPY@
N_SCOPY@ endp
SCOPY@  label far
F_SCOPY@ proc far
        push    bp
        mov     bp, sp
        push    si
        push    di
        push    ds
        lds     si, dword ptr [bp+6]    ; source
        les     di, dword ptr [bp+10]   ; destination
        cld
        shr     cx, 1
        rep     movsw
        adc     cx, cx
        rep     movsb
        pop     ds
        pop     di
        pop     si
        pop     bp
        ret     8
F_SCOPY@ endp
_TEXT   ends
        end
