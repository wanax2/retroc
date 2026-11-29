// rt86.cpp - hand-assembled runtime support, generated for the selected memory model:
// startup, long arithmetic, huge pointers, FPU helpers, int86x, setjmp/longjmp
#include "obj.h"
#include "ast.h"

static void addChunk(ObjModule* m, Asm& a, const std::string& name) {
    a.finish();
    Chunk c;
    c.sec = SEC_CODE;
    c.bytes = a.b;
    c.relocs = a.relocs;
    c.syms.push_back({name, 0});
    for (auto& s : a.localSyms) c.syms.push_back(s);
    m->chunks.push_back(c);
}

ObjModule* buildRuntimeModule() {
    ObjModule* m = new ObjModule();
    m->name = "C0";
    m->isLibrary = true;
    const bool farCode = g_model.farCode, farData = g_model.farData, tiny = g_model.tiny;
    auto pubRet = [&](Asm& a) { if (farCode) a.retf(); else a.ret(); };
    const int argBase = farCode ? 6 : 4;        // first argument relative to BP
    const int ptrSize = farData ? 4 : 2;

    // ------------------------------------------------ __start
    {
        Asm a;
        if (tiny) {
            // .COM: CS = DS = ES = SS = PSP, SP near the top of the 64K segment
            a.movRS(BX, ES);
            a.movRI(SP, 0xFFFE);
        } else {
            a.movRSeg(AX, "DGROUP");
            a.movSR(DS, AX);
            if (!farData) {
                a.db(0xFA);
                a.movSR(SS, AX);
                a.movRI(SP, 0xFFFE);
                a.db(0xFB);
            }
            a.movRS(BX, ES);          // PSP segment
        }
        // release memory beyond the end of the stack so DOS allocations (farmalloc) work
        a.push(BX);
        a.movRR(AX, SP);
        a.movRI8(CL, 4);
        a.shrCL(AX);
        a.inc(AX);
        a.movRS(DX, SS);
        a.aluRR(A_ADD, AX, DX);
        a.aluRR(A_SUB, AX, BX);
        a.movSR(ES, BX);
        a.movRR(BX, AX);
        a.movRI8(AH, 0x4A);
        a.int_(0x21);
        a.pop(BX);
        // clear BSS
        a.pushS(DS); a.popS(ES);
        a.movRSym(DI, "__bss_start");
        a.movRSym(CX, "__end");
        a.aluRR(A_SUB, CX, DI);
        a.aluRR(A_XOR, AX, AX);
        a.db(0xFC);
        a.db(0xF3); a.db(0xAA);           // rep stosb
        a.movMR(Mem::abs("__psp"), BX);
        a.fpu2(0xDB, 0xE3);               // finit
        if (farCode) a.callFar("__c0main"); else a.call("__c0main");
        a.movRI(AX, 0x4C00);
        a.int_(0x21);
        addChunk(m, a, "__start");
    }
    // ------------------------------------------------ C++ static initialization (filled in by the linker)
    {
        Asm a;
        pubRet(a);
        addChunk(m, a, "__rcc_call_inits");
    }
    // ------------------------------------------------ __lmul: DX:AX *= CX:BX
    {
        Asm a;
        a.push(SI); a.push(DI);
        a.movRR(SI, AX); a.movRR(DI, DX);
        a.movRR(AX, SI); a.mul(CX); a.movRR(CX, AX);
        a.movRR(AX, DI); a.mul(BX); a.aluRR(A_ADD, CX, AX);
        a.movRR(AX, SI); a.mul(BX);
        a.aluRR(A_ADD, DX, CX);
        a.pop(DI); a.pop(SI);
        pubRet(a);
        addChunk(m, a, "__lmul");
    }
    // ------------------------------------------------ __udivmod32 (internal, near): DX:AX / CX:BX -> q DX:AX, r CX:BX
    {
        Asm a;
        a.push(BP); a.push(SI); a.push(DI);
        int slow = a.newLabel();
        a.test(CX, CX);
        a.jcc(C_NE, slow);
        a.test(BX, BX);
        a.jcc(C_E, slow);
        a.movRR(SI, AX);
        a.movRR(AX, DX);
        a.aluRR(A_XOR, DX, DX);
        a.div(BX);
        a.movRR(DI, AX);
        a.movRR(AX, SI);
        a.div(BX);
        a.movRR(BX, DX);
        a.movRR(DX, DI);
        a.aluRR(A_XOR, CX, CX);
        a.pop(DI); a.pop(SI); a.pop(BP);
        a.ret();
        a.bind(slow);
        a.aluRR(A_XOR, SI, SI);
        a.aluRR(A_XOR, DI, DI);
        a.movRI(BP, 32);
        int loop = a.newLabel(), skip = a.newLabel(), sub = a.newLabel();
        a.bind(loop);
        a.shl1(AX); a.rcl1(DX); a.rcl1(DI); a.rcl1(SI);
        a.aluRR(A_CMP, SI, CX);
        a.jccShort(C_B, skip);
        a.jccShort(C_A, sub);
        a.aluRR(A_CMP, DI, BX);
        a.jccShort(C_B, skip);
        a.bind(sub);
        a.aluRR(A_SUB, DI, BX);
        a.aluRR(A_SBB, SI, CX);
        a.inc(AX);
        a.bind(skip);
        a.dec(BP);
        a.jcc(C_NE, loop);
        a.movRR(BX, DI);
        a.movRR(CX, SI);
        a.pop(DI); a.pop(SI); a.pop(BP);
        a.ret();
        addChunk(m, a, "__udivmod32");
    }
    auto neg32 = [](Asm& a, int hi, int lo) { a.neg(hi); a.neg(lo); a.aluRI(A_SBB, hi, 0); };
    {
        Asm a;
        a.call("__udivmod32");
        pubRet(a);
        addChunk(m, a, "__uldiv");
    }
    {
        Asm a;
        a.call("__udivmod32");
        a.movRR(AX, BX); a.movRR(DX, CX);
        pubRet(a);
        addChunk(m, a, "__ulmod");
    }
    {
        Asm a;
        a.push(SI);
        a.movRR(SI, DX);
        a.aluRR(A_XOR, SI, CX);
        int l1 = a.newLabel(), l2 = a.newLabel(), l3 = a.newLabel();
        a.test(DX, DX); a.jccShort(C_NS, l1); neg32(a, DX, AX); a.bind(l1);
        a.test(CX, CX); a.jccShort(C_NS, l2); neg32(a, CX, BX); a.bind(l2);
        a.call("__udivmod32");
        a.test(SI, SI); a.jccShort(C_NS, l3); neg32(a, DX, AX); a.bind(l3);
        a.pop(SI);
        pubRet(a);
        addChunk(m, a, "__ldiv");
    }
    {
        Asm a;
        a.push(SI);
        a.movRR(SI, DX);
        int l1 = a.newLabel(), l2 = a.newLabel(), l3 = a.newLabel();
        a.test(DX, DX); a.jccShort(C_NS, l1); neg32(a, DX, AX); a.bind(l1);
        a.test(CX, CX); a.jccShort(C_NS, l2); neg32(a, CX, BX); a.bind(l2);
        a.call("__udivmod32");
        a.movRR(AX, BX); a.movRR(DX, CX);
        a.test(SI, SI); a.jccShort(C_NS, l3); neg32(a, DX, AX); a.bind(l3);
        a.pop(SI);
        pubRet(a);
        addChunk(m, a, "__lmod");
    }
    // ------------------------------------------------ shifts: DX:AX by CL
    struct { const char* name; int kind; } shifts[] = {{"__lshl", 0}, {"__lshr", 1}, {"__lsar", 2}};
    for (auto& s : shifts) {
        Asm a;
        a.movRI8(CH, 0);
        a.aluRI8(A_AND, CL, 31);
        int done = a.newLabel(), loop = a.newLabel();
        a.db(0xE3); a.fixes.push_back({a.pos(), done, true}); a.db(0);   // jcxz done
        a.bind(loop);
        if (s.kind == 0) { a.shl1(AX); a.rcl1(DX); }
        else if (s.kind == 1) { a.shr1(DX); a.rcr1(AX); }
        else { a.sar1(DX); a.rcr1(AX); }
        a.loop(loop);
        a.bind(done);
        pubRet(a);
        addChunk(m, a, s.name);
    }
    // ------------------------------------------------ huge pointers
    // __hpadd: huge pointer DX:AX + long CX:BX -> normalized DX:AX
    {
        Asm a;
        a.push(SI); a.push(DI);
        a.push(CX);
        a.movRI8(CL, 4);
        a.movRR(SI, DX); a.shlCL(SI);
        a.movRR(DI, DX); a.movRI8(CL, 12); a.shrCL(DI);
        a.aluRR(A_ADD, SI, AX); a.aluRI(A_ADC, DI, 0);
        a.pop(CX);
        a.aluRR(A_ADD, SI, BX); a.aluRR(A_ADC, DI, CX);
        a.movRR(AX, SI); a.aluRI(A_AND, AX, 15);
        a.movRI8(CL, 4); a.shrCL(SI);
        a.movRR(DX, DI); a.movRI8(CL, 12); a.shlCL(DX);
        a.aluRR(A_OR, DX, SI);
        a.pop(DI); a.pop(SI);
        pubRet(a);
        addChunk(m, a, "__hpadd");
    }
    // __hpdiff: (DX:AX) - (CX:BX) as linear byte difference -> DX:AX
    {
        Asm a;
        a.push(BP); a.movRR(BP, SP);
        a.push(SI); a.push(DI);
        a.push(CX); a.push(BX);                      // [bp-6] seg2, [bp-8] off2
        a.movRI8(CL, 4); a.movRR(SI, DX); a.shlCL(SI);
        a.movRR(DI, DX); a.movRI8(CL, 12); a.shrCL(DI);
        a.aluRR(A_ADD, SI, AX); a.aluRI(A_ADC, DI, 0);
        a.movRM(BX, Mem::bp(-6));
        a.movRR(AX, BX); a.movRI8(CL, 4); a.shlCL(AX);
        a.movRR(DX, BX); a.movRI8(CL, 12); a.shrCL(DX);
        a.aluRM(A_ADD, AX, Mem::bp(-8)); a.aluRI(A_ADC, DX, 0);
        a.aluRR(A_SUB, SI, AX); a.aluRR(A_SBB, DI, DX);
        a.movRR(AX, SI); a.movRR(DX, DI);
        a.pop(BX); a.pop(CX);
        a.pop(DI); a.pop(SI); a.pop(BP);
        pubRet(a);
        addChunk(m, a, "__hpdiff");
    }
    // ------------------------------------------------ __ftol: ST0 -> DX:AX (truncate), pops ST0. preserves BX,CX
    {
        Asm a;
        a.push(BP);
        a.movRR(BP, SP);
        a.aluRI(A_SUB, SP, 12);
        a.fstcw(Mem::bp(-2));
        a.fw();
        a.movRM(AX, Mem::bp(-2));
        a.aluRI8(A_OR, AH, 0x0C);
        a.movMR(Mem::bp(-4), AX);
        a.fldcw(Mem::bp(-4));
        a.fistpQ(Mem::bp(-12));
        a.fldcw(Mem::bp(-2));
        a.fw();
        a.movRM(AX, Mem::bp(-12));
        a.movRM(DX, Mem::bp(-10));
        a.movRR(SP, BP);
        a.pop(BP);
        pubRet(a);
        addChunk(m, a, "__ftol");
    }
    // ------------------------------------------------ int int86x(int intno, union REGS *in, union REGS *out, struct SREGS *s)
    {
        Asm a;
        const int pIntno = argBase, pIn = argBase + 2, pOut = pIn + ptrSize, pSregs = pOut + ptrSize;
        auto loadPtr = [&](int reg, int off) {        // reg <- pointer argument (DS adjusted for far data)
            if (farData) a.lds(reg, Mem::bp(off)); else a.movRM(reg, Mem::bp(off));
        };
        auto restoreDS = [&]() { a.movSM(DS, Mem::bp(-6)); };
        a.push(BP); a.movRR(BP, SP);
        a.push(SI); a.push(DI); a.pushS(DS);          // [bp-2] si, [bp-4] di, [bp-6] ds
        a.push(AX); a.push(AX);                       // [bp-10] vector offset, [bp-8] vector segment
        // fetch the interrupt vector (no self-modifying code: that breaks with prefetch
        // queues and recompiling emulators)
        a.movRM(BX, Mem::bp(pIntno));
        a.aluRI(A_AND, BX, 0xFF);
        a.aluRR(A_ADD, BX, BX);
        a.aluRR(A_ADD, BX, BX);
        a.aluRR(A_XOR, AX, AX);
        a.movSR(ES, AX);
        a.movRM(AX, Mem::bx(0).withSeg(ES));
        a.movMR(Mem::bp(-10), AX);
        a.movRM(AX, Mem::bx(2).withSeg(ES));
        a.movMR(Mem::bp(-8), AX);
        loadPtr(SI, pSregs);
        a.pushM(Mem::si(6));                          // desired DS
        a.movRM(AX, Mem::si(0));
        a.movSR(ES, AX);                              // desired ES
        restoreDS();
        loadPtr(SI, pIn);
        a.movRM(AX, Mem::si(0));
        a.movRM(BX, Mem::si(2));
        a.movRM(CX, Mem::si(4));
        a.movRM(DX, Mem::si(6));
        a.movRM(DI, Mem::si(10));
        a.movRM(SI, Mem::si(8));
        a.popS(DS);
        a.db(0x9C);                                   // pushf
        a.db(0xFA);                                   // cli   (like INT)
        a.callFarM(Mem::bp(-10));                     // call far [bp-10]; the handler's IRET pops the flags
        a.pushS(DS);
        a.push(SI);
        a.db(0x9C);                                    // pushf
        a.pushS(ES);
        restoreDS();
        loadPtr(SI, pOut);
        a.movMR(Mem::si(0), AX);
        a.movMR(Mem::si(2), BX);
        a.movMR(Mem::si(4), CX);
        a.movMR(Mem::si(6), DX);
        a.movMR(Mem::si(10), DI);
        a.pop(CX);                                     // returned ES
        a.pop(AX);                                     // flags
        a.movMR(Mem::si(14), AX);
        a.aluRI(A_AND, AX, 1);
        a.movMR(Mem::si(12), AX);
        a.pop(AX);                                     // returned SI
        a.movMR(Mem::si(8), AX);
        a.pop(DX);                                     // returned DS
        restoreDS();
        loadPtr(SI, pSregs);
        a.movMR(Mem::si(6), DX);
        a.movMR(Mem::si(0), CX);
        restoreDS();
        loadPtr(SI, pOut);
        a.movRM(AX, Mem::si(0));
        a.lea(SP, Mem::bp(-6));
        a.popS(DS);
        a.pop(DI); a.pop(SI); a.pop(BP);
        pubRet(a);
        addChunk(m, a, "_int86x");
    }
    // ------------------------------------------------ setjmp / longjmp
    // jmp_buf: sp 0, bp 2, si 4, di 6, ip 8, ss 10, flag 12, cs 14, es 16, ds 18
    {
        Asm a;
        const int retSize = farCode ? 4 : 2;
        a.push(BP); a.movRR(BP, SP);
        if (farData) a.les(BX, Mem::bp(argBase));
        else { a.movRM(BX, Mem::bp(argBase)); a.pushS(DS); a.popS(ES); }
        Mem j = Mem::bx(0).withSeg(ES);
        a.lea(AX, Mem::bp(2 + retSize));
        a.movMR(j.plus(0), AX);
        a.movRM(AX, Mem::bp(0)); a.movMR(j.plus(2), AX);
        a.movMR(j.plus(4), SI);
        a.movMR(j.plus(6), DI);
        a.movRM(AX, Mem::bp(2)); a.movMR(j.plus(8), AX);
        a.movMS(j.plus(10), SS);
        if (farCode) { a.movRM(AX, Mem::bp(4)); a.movMR(j.plus(14), AX); }
        a.movMS(j.plus(18), DS);
        a.aluRR(A_XOR, AX, AX);
        a.pop(BP);
        pubRet(a);
        addChunk(m, a, "_setjmp");
    }
    {
        Asm a;
        a.push(BP); a.movRR(BP, SP);
        a.movRM(DX, Mem::bp(argBase + ptrSize));      // value
        if (farData) a.les(BX, Mem::bp(argBase));
        else { a.movRM(BX, Mem::bp(argBase)); a.pushS(DS); a.popS(ES); }
        Mem j = Mem::bx(0).withSeg(ES);
        int ok = a.newLabel();
        a.test(DX, DX);
        a.jccShort(C_NE, ok);
        a.inc(DX);
        a.bind(ok);
        a.movRM(SI, j.plus(4));
        a.movRM(DI, j.plus(6));
        a.movRM(BP, j.plus(2));
        a.movRM(CX, j.plus(8));
        if (farCode) a.movRM(AX, j.plus(14));
        a.movRM(SP, j.plus(0));
        if (farCode) {
            a.push(AX);         // cs
            a.push(CX);         // ip
            a.movRR(AX, DX);
            a.retf();
        } else {
            a.movRR(AX, DX);
            a.jmpR(CX);
        }
        addChunk(m, a, "_longjmp");
    }
    return m;
}
