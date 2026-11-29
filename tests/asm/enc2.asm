; 8087 encodings
        .model tiny
        .8087
        .code
        org 100h
start:
        fld st(1)
        fld dword ptr [bx]
        fld qword ptr [bx]
        fld tbyte ptr [bx]
        fld r4
        fld r8
        fld r10
        fst st(2)
        fst r4
        fst r8
        fstp st(3)
        fstp r4
        fstp r8
        fstp r10
        fild w2
        fild d4
        fild q8
        fist w2
        fist d4
        fistp w2
        fistp d4
        fistp q8
        fbld r10
        fbstp r10
        fadd
        fadd st,st(2)
        fadd st(2),st
        fadd r4
        fadd r8
        fsub
        fsub st,st(1)
        fsub st(1),st
        fsubr st,st(1)
        fsubr st(1),st
        fmul st(3),st
        fdiv st,st(4)
        fdiv st(4),st
        fdivr st,st(4)
        fdivr st(4),st
        fsub r8
        fsubr r4
        fdiv r8
        fdivr r8
        fcom
        fcom st(2)
        fcom r4
        fcomp
        fcomp r8
        fcompp
        faddp st(2),st
        fmulp st(1),st
        fsubp st(1),st
        fsubrp st(1),st
        fdivp st(1),st
        fdivrp st(1),st
        fiadd w2
        fiadd d4
        fimul w2
        fisub d4
        fisubr w2
        fidiv d4
        fidivr w2
        ficom w2
        ficomp d4
        fxch
        fxch st(3)
        ffree st(5)
        fchs
        fabs
        ftst
        fxam
        fld1
        fldz
        fldpi
        fldl2e
        fldl2t
        fldlg2
        fldln2
        f2xm1
        fyl2x
        fptan
        fpatan
        fxtract
        fprem
        fdecstp
        fincstp
        fyl2xp1
        fsqrt
        frndint
        fscale
        fnop
        finit
        fninit
        fclex
        fnclex
        fstsw w2
        fnstsw w2
        fstcw w2
        fnstcw w2
        fldcw w2
        fstenv env
        fldenv env
        fsave env
        frstor env
        fwait
        fld es:r4
r4      dd 1.5
r8      dq 2.25
r10     dt 3.0
w2      dw 0
d4      dd 0
q8      dq 0
env     db 94 dup (0)
        end start
