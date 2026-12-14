#include <cstdio>
#include <cstring>

#include <libasr/codegen/native/amd64.h>

namespace LCompilers {

struct Amd64Lit {
    uint64_t lo;
    uint64_t hi;
    int32_t size;
    int32_t label;
};

struct Amd64Emit {
    Amd64Unit *u;
    MachFun *f;
    std::string *out;
    int32_t lbase;
    int32_t frame;
    int32_t spill_off;
    int32_t local_off;
    int32_t save_off;
    Vec<Amd64Lit> lits;
};

static const char *amd64_names[4][16] = {
    { "al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
      "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b" },
    { "ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
      "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w" },
    { "eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
      "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d" },
    { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
      "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15" }
};

static std::string e_num(int64_t v) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%lld", (long long)v);
    return buf;
}

static std::string e_phys(int32_t p, int32_t size) {
    if (p >= AMD64_XMM0) return "%xmm" + e_num(p - AMD64_XMM0);
    int32_t row = size == 8 ? 0 : (size == 16 ? 1 : (size == 32 ? 2 : 3));
    return std::string("%") + amd64_names[row][p];
}

static bool e_stk(const Amd64Emit *E, int32_t r) {
    return E->f->regs.p[r].loc < 0;
}

static std::string e_loc(const Amd64Emit *E, int32_t r, int32_t size) {
    int32_t loc = E->f->regs.p[r].loc;
    if (loc >= 0) return e_phys(loc, size);
    return e_num(E->spill_off + 8 * mach_slot(loc)) + "(%rsp)";
}

static void e_op0(Amd64Emit *E, const char *mn) {
    *E->out += "\t";
    *E->out += mn;
    *E->out += "\n";
}

static void e_op1(Amd64Emit *E, const char *mn, const std::string &a) {
    *E->out += "\t";
    *E->out += mn;
    *E->out += "\t";
    *E->out += a;
    *E->out += "\n";
}

static void e_op2(Amd64Emit *E, const char *mn, const std::string &a,
        const std::string &b) {
    *E->out += "\t";
    *E->out += mn;
    *E->out += "\t";
    *E->out += a;
    *E->out += ", ";
    *E->out += b;
    *E->out += "\n";
}

static std::string e_label(const Amd64Emit *E, int32_t label) {
    return ".L" + e_num(E->lbase + label);
}

static const char *e_fmov(uint8_t ty) {
    return ty == CMM_F32 ? "movss" : "movsd";
}

static int32_t e_ldi(Amd64Emit *E, int32_t r, int32_t scratch) {
    if (!e_stk(E, r)) return E->f->regs.p[r].loc;
    e_op2(E, "movq", e_loc(E, r, 64), e_phys(scratch, 64));
    return scratch;
}

static int32_t e_ldf(Amd64Emit *E, int32_t r, int32_t scratch) {
    if (!e_stk(E, r)) return E->f->regs.p[r].loc;
    e_op2(E, e_fmov(E->f->regs.p[r].ty), e_loc(E, r, 64), e_phys(scratch, 64));
    return scratch;
}

static int32_t e_dsti(const Amd64Emit *E, int32_t r) {
    return e_stk(E, r) ? AMD64_R11 : E->f->regs.p[r].loc;
}

static int32_t e_dstf(const Amd64Emit *E, int32_t r) {
    return e_stk(E, r) ? AMD64_XMM15 : E->f->regs.p[r].loc;
}

static void e_sti(Amd64Emit *E, int32_t r, int32_t from) {
    if (e_stk(E, r)) e_op2(E, "movq", e_phys(from, 64), e_loc(E, r, 64));
}

static void e_stf(Amd64Emit *E, int32_t r, int32_t from) {
    if (!e_stk(E, r)) return;
    e_op2(E, e_fmov(E->f->regs.p[r].ty), e_phys(from, 64), e_loc(E, r, 64));
}

static std::string e_lit(Amd64Emit *E, uint64_t lo, uint64_t hi, int32_t size) {
    size_t from = E->lits.n > 256 ? E->lits.n - 256 : 0;
    for (size_t k = from; k < E->lits.n; k++) {
        const Amd64Lit *l = &E->lits.p[k];
        if (l->lo == lo && l->hi == hi && l->size == size) {
            return ".LC" + e_num(l->label) + "(%rip)";
        }
    }
    Amd64Lit l;
    l.lo = lo;
    l.hi = hi;
    l.size = size;
    l.label = E->u->nlits++;
    E->lits.push_back(*E->f->al, l);
    return ".LC" + e_num(l.label) + "(%rip)";
}

static uint64_t e_bits(double x, uint8_t ty) {
    uint64_t bits = 0;
    if (ty == CMM_F32) {
        float s = (float)x;
        uint32_t b32 = 0;
        memcpy(&b32, &s, sizeof(b32));
        bits = b32;
    } else {
        memcpy(&bits, &x, sizeof(bits));
    }
    return bits;
}

static void e_move(Amd64Emit *E, const MachIns *x) {
    const MachFun *f = E->f;
    int32_t src = x->arg[0];
    int32_t dst = x->res;
    if (f->regs.p[src].loc == f->regs.p[dst].loc) return;
    bool ss = e_stk(E, src);
    bool ds = e_stk(E, dst);
    if (f->regs.p[dst].cls == MACH_CLS_INT) {
        if (ss && ds) {
            e_op2(E, "movq", e_loc(E, src, 64), "%r10");
            e_op2(E, "movq", "%r10", e_loc(E, dst, 64));
        } else {
            e_op2(E, "movq", e_loc(E, src, 64), e_loc(E, dst, 64));
        }
        return;
    }
    if (!ss && !ds) {
        e_op2(E, "movaps", e_loc(E, src, 64), e_loc(E, dst, 64));
        return;
    }
    const char *mn = e_fmov(f->regs.p[ss ? src : dst].ty);
    if (ss && ds) {
        e_op2(E, mn, e_loc(E, src, 64), "%xmm15");
        e_op2(E, mn, "%xmm15", e_loc(E, dst, 64));
    } else {
        e_op2(E, mn, e_loc(E, src, 64), e_loc(E, dst, 64));
    }
}

static void e_const_int(Amd64Emit *E, const MachIns *x) {
    int32_t d = e_dsti(E, x->res);
    bool stk = e_stk(E, x->res);
    if (x->imm >= INT32_MIN && x->imm <= INT32_MAX) {
        if (stk) {
            e_op2(E, "movq", "$" + e_num(x->imm), e_loc(E, x->res, 64));
        } else if (x->imm == 0) {
            e_op2(E, "xorl", e_phys(d, 32), e_phys(d, 32));
        } else if (x->imm > 0) {
            e_op2(E, "movl", "$" + e_num(x->imm), e_phys(d, 32));
        } else {
            e_op2(E, "movq", "$" + e_num(x->imm), e_phys(d, 64));
        }
        return;
    }
    e_op2(E, "movabsq", "$" + e_num(x->imm), e_phys(d, 64));
    e_sti(E, x->res, d);
}

static void e_const_flt(Amd64Emit *E, const MachIns *x) {
    int32_t d = e_dstf(E, x->res);
    uint64_t bits = e_bits(x->f, x->ty);
    if (bits == 0) {
        e_op2(E, "xorps", e_phys(d, 64), e_phys(d, 64));
    } else {
        e_op2(E, e_fmov(x->ty), e_lit(E, bits, 0, x->ty == CMM_F32 ? 4 : 8),
            e_phys(d, 64));
    }
    e_stf(E, x->res, d);
}

static std::string e_mem(Amd64Emit *E, const MachIns *x) {
    if (x->sym != nullptr) {
        std::string s = x->sym;
        if (x->disp > 0) s += "+" + e_num(x->disp);
        if (x->disp < 0) s += e_num(x->disp);
        return s + "(%rip)";
    }
    std::string s;
    int32_t disp = x->disp + ((x->flags & MACH_FRAME) ? E->local_off : 0);
    if (disp != 0) s = e_num(disp);
    s += "(";
    if (x->arg[0] >= 0) s += e_phys(e_ldi(E, x->arg[0], AMD64_R10), 64);
    if (x->arg[1] >= 0) {
        s += "," + e_phys(e_ldi(E, x->arg[1], AMD64_R11), 64);
        s += "," + e_num(x->scale);
    }
    return s + ")";
}

static void e_load(Amd64Emit *E, const MachIns *x) {
    std::string mem = e_mem(E, x);
    if (x->chunk == CMM_SINGLE || x->chunk == CMM_DOUBLE) {
        int32_t d = e_dstf(E, x->res);
        e_op2(E, x->chunk == CMM_SINGLE ? "movss" : "movsd", mem, e_phys(d, 64));
        e_stf(E, x->res, d);
        return;
    }
    int32_t d = e_dsti(E, x->res);
    switch (x->chunk) {
        case CMM_S8: e_op2(E, "movsbq", mem, e_phys(d, 64)); break;
        case CMM_U8: e_op2(E, "movzbl", mem, e_phys(d, 32)); break;
        case CMM_S16: e_op2(E, "movswq", mem, e_phys(d, 64)); break;
        case CMM_U16: e_op2(E, "movzwl", mem, e_phys(d, 32)); break;
        case CMM_S32: e_op2(E, "movslq", mem, e_phys(d, 64)); break;
        case CMM_U32: e_op2(E, "movl", mem, e_phys(d, 32)); break;
        default: e_op2(E, "movq", mem, e_phys(d, 64)); break;
    }
    e_sti(E, x->res, d);
}

static void e_loadarg(Amd64Emit *E, const MachIns *x) {
    std::string mem = e_num(E->frame + 8 + x->imm) + "(%rsp)";
    uint8_t ty = E->f->regs.p[x->res].ty;
    if (ty == CMM_INT) {
        int32_t d = e_dsti(E, x->res);
        e_op2(E, "movq", mem, e_phys(d, 64));
        e_sti(E, x->res, d);
    } else {
        int32_t d = e_dstf(E, x->res);
        e_op2(E, e_fmov(ty), mem, e_phys(d, 64));
        e_stf(E, x->res, d);
    }
}

static void e_store(Amd64Emit *E, const MachIns *x) {
    static const char *mn[] = {
        "movb", "movb", "movw", "movw", "movl", "movl", "movq"
    };
    static const int32_t size[] = { 8, 8, 16, 16, 32, 32, 64 };
    std::string mem = e_mem(E, x);
    if (x->chunk == CMM_SINGLE || x->chunk == CMM_DOUBLE) {
        int32_t v = e_ldf(E, x->arg[2], AMD64_XMM15);
        e_op2(E, x->chunk == CMM_SINGLE ? "movss" : "movsd", e_phys(v, 64), mem);
        return;
    }
    if (x->flags & MACH_IMM) {
        e_op2(E, mn[x->chunk], "$" + e_num(x->imm), mem);
        return;
    }
    int32_t v = E->f->regs.p[x->arg[2]].loc;
    if (e_stk(E, x->arg[2])) {
        if (x->arg[1] >= 0 && e_stk(E, x->arg[1])) {
            e_op2(E, "leaq", mem, "%r10");
            mem = "(%r10)";
        }
        v = e_ldi(E, x->arg[2], AMD64_R11);
    }
    e_op2(E, mn[x->chunk], e_phys(v, size[x->chunk]), mem);
}

static void e_arith(Amd64Emit *E, const MachIns *x, const char *mn) {
    std::string dst = e_loc(E, x->res, 64);
    if (x->flags & MACH_IMM) {
        e_op2(E, mn, "$" + e_num(x->imm), dst);
        return;
    }
    if (e_stk(E, x->res) && e_stk(E, x->arg[1])) {
        e_op2(E, "movq", e_loc(E, x->arg[1], 64), "%r10");
        e_op2(E, mn, "%r10", dst);
        return;
    }
    e_op2(E, mn, e_loc(E, x->arg[1], 64), dst);
}

static void e_mul(Amd64Emit *E, const MachIns *x) {
    int32_t d = e_ldi(E, x->res, AMD64_R11);
    if (x->flags & MACH_IMM) {
        *E->out += "\timulq\t$" + e_num(x->imm) + ", " + e_phys(d, 64) + ", "
            + e_phys(d, 64) + "\n";
    } else {
        e_op2(E, "imulq", e_loc(E, x->arg[1], 64), e_phys(d, 64));
    }
    e_sti(E, x->res, d);
}

static void e_shift(Amd64Emit *E, const MachIns *x, const char *mn) {
    std::string dst = e_loc(E, x->res, 64);
    if (x->flags & MACH_IMM) {
        e_op2(E, mn, "$" + e_num(x->imm), dst);
    } else {
        e_op2(E, mn, "%cl", dst);
    }
}

static const char *e_cc(uint8_t cc) {
    static const char *names[] = {
        "e", "ne", "l", "le", "g", "ge", "b", "be", "a", "ae"
    };
    return names[cc];
}

static void e_cmp(Amd64Emit *E, const MachIns *x) {
    if (x->flags & MACH_IMM) {
        e_op2(E, "cmpq", "$" + e_num(x->imm), e_loc(E, x->arg[0], 64));
        return;
    }
    if (e_stk(E, x->arg[0]) && e_stk(E, x->arg[1])) {
        int32_t a = e_ldi(E, x->arg[0], AMD64_R10);
        e_op2(E, "cmpq", e_loc(E, x->arg[1], 64), e_phys(a, 64));
        return;
    }
    e_op2(E, "cmpq", e_loc(E, x->arg[1], 64), e_loc(E, x->arg[0], 64));
}

static void e_fcmp(Amd64Emit *E, const MachIns *x) {
    int32_t a = e_ldf(E, x->arg[0], AMD64_XMM15);
    e_op2(E, x->ty == CMM_F32 ? "ucomiss" : "ucomisd", e_loc(E, x->arg[1], 64),
        e_phys(a, 64));
}

static void e_setcc(Amd64Emit *E, const MachIns *x, const char *cc) {
    int32_t d = e_dsti(E, x->res);
    e_op1(E, (std::string("set") + cc).c_str(), e_phys(d, 8));
    e_op2(E, "movzbl", e_phys(d, 8), e_phys(d, 32));
    e_sti(E, x->res, d);
}

static void e_fcmpset(Amd64Emit *E, const MachIns *x) {
    e_fcmp(E, x);
    if (x->cc == MACH_GT) {
        e_setcc(E, x, "a");
        return;
    }
    if (x->cc == MACH_GE) {
        e_setcc(E, x, "ae");
        return;
    }
    int32_t d = e_dsti(E, x->res);
    bool eq = x->cc == MACH_EQ;
    e_op1(E, eq ? "sete" : "setne", e_phys(d, 8));
    e_op1(E, eq ? "setnp" : "setp", "%r10b");
    e_op2(E, eq ? "andb" : "orb", "%r10b", e_phys(d, 8));
    e_op2(E, "movzbl", e_phys(d, 8), e_phys(d, 32));
    e_sti(E, x->res, d);
}

static void e_fcmpbr(Amd64Emit *E, const MachIns *x) {
    std::string target = e_label(E, x->label);
    if ((x->flags & MACH_NEGATE) == 0) {
        mach_fail(E->f, "amd64: unnegated float branch");
        return;
    }
    e_fcmp(E, x);
    switch (x->cc) {
        case MACH_GT:
            e_op1(E, "jbe", target);
            break;
        case MACH_GE:
            e_op1(E, "jb", target);
            break;
        case MACH_EQ:
            e_op1(E, "jne", target);
            e_op1(E, "jp", target);
            break;
        default:
            e_op1(E, "jp", "1f");
            e_op1(E, "je", target);
            *E->out += "1:\n";
            break;
    }
}

static void e_ext(Amd64Emit *E, const MachIns *x) {
    int32_t d = e_dsti(E, x->res);
    int32_t bits = (int32_t)x->imm;
    std::string src = e_loc(E, x->arg[0], bits);
    if (x->op == MACH_SEXT) {
        const char *mn = bits == 8 ? "movsbq" : (bits == 16 ? "movswq" : "movslq");
        e_op2(E, mn, src, e_phys(d, 64));
    } else {
        const char *mn = bits == 8 ? "movzbl" : (bits == 16 ? "movzwl" : "movl");
        e_op2(E, mn, src, e_phys(d, 32));
    }
    e_sti(E, x->res, d);
}

static void e_fmask(Amd64Emit *E, const MachIns *x) {
    int32_t d = e_ldf(E, x->res, AMD64_XMM15);
    bool neg = x->op == MACH_NEGF;
    uint64_t lo = 0;
    uint64_t hi = neg ? 0 : ~(uint64_t)0;
    if (x->ty == CMM_F32) {
        lo = neg ? 0x80000000u : 0xffffffff7fffffffu;
    } else {
        lo = neg ? 0x8000000000000000u : 0x7fffffffffffffffu;
    }
    const char *mn = x->ty == CMM_F32 ? (neg ? "xorps" : "andps")
        : (neg ? "xorpd" : "andpd");
    e_op2(E, mn, e_lit(E, lo, hi, 16), e_phys(d, 64));
    e_stf(E, x->res, d);
}

static void e_farith(Amd64Emit *E, const MachIns *x, const char *base) {
    int32_t d = e_ldf(E, x->res, AMD64_XMM15);
    std::string mn = std::string(base) + (x->ty == CMM_F32 ? "ss" : "sd");
    e_op2(E, mn.c_str(), e_loc(E, x->arg[1], 64), e_phys(d, 64));
    e_stf(E, x->res, d);
}

static void e_conv(Amd64Emit *E, const MachIns *x) {
    std::string src = e_loc(E, x->arg[0], 64);
    if (x->op == MACH_INTOFFLT) {
        int32_t d = e_dsti(E, x->res);
        e_op2(E, x->ty == CMM_F32 ? "cvttss2siq" : "cvttsd2siq", src,
            e_phys(d, 64));
        e_sti(E, x->res, d);
        return;
    }
    int32_t d = e_dstf(E, x->res);
    if (x->op == MACH_FLTOFINT) {
        e_op2(E, x->ty == CMM_F32 ? "cvtsi2ssq" : "cvtsi2sdq", src, e_phys(d, 64));
    } else {
        e_op2(E, x->ty == CMM_F32 ? "cvtsd2ss" : "cvtss2sd", src, e_phys(d, 64));
    }
    e_stf(E, x->res, d);
}

static void e_saves(Amd64Emit *E, bool restore) {
    int32_t k = 0;
    for (int32_t p = 0; p < AMD64_XMM0; p++) {
        if (((E->f->used_callee >> p) & 1) == 0) continue;
        int32_t off = E->save_off + 8 * k++;
        std::string mem = e_num(off) + "(%rsp)";
        if (restore) {
            e_op2(E, "movq", mem, e_phys(p, 64));
        } else {
            e_op2(E, "movq", e_phys(p, 64), mem);
            *E->out += "\t.cfi_offset " + e_phys(p, 64) + ", "
                + e_num(off - E->frame - 8) + "\n";
        }
    }
}

static void e_ret(Amd64Emit *E) {
    if (E->frame == 0) {
        e_op0(E, "ret");
        return;
    }
    *E->out += "\t.cfi_remember_state\n";
    e_saves(E, true);
    e_op2(E, "addq", "$" + e_num(E->frame), "%rsp");
    *E->out += "\t.cfi_adjust_cfa_offset " + e_num(-E->frame) + "\n";
    e_op0(E, "ret");
    *E->out += "\t.cfi_restore_state\n";
}

static void e_ins(Amd64Emit *E, const MachIns *x) {
    switch (x->op) {
        case MACH_MOVE: e_move(E, x); break;
        case MACH_CONST_INT: e_const_int(E, x); break;
        case MACH_CONST_FLT: e_const_flt(E, x); break;
        case MACH_CONST_SYM: {
            int32_t d = e_dsti(E, x->res);
            e_op2(E, "leaq", std::string(x->sym) + "(%rip)", e_phys(d, 64));
            e_sti(E, x->res, d);
            break;
        }
        case MACH_FRAMEADDR: {
            int32_t d = e_dsti(E, x->res);
            e_op2(E, "leaq", e_num(E->local_off + x->disp) + "(%rsp)",
                e_phys(d, 64));
            e_sti(E, x->res, d);
            break;
        }
        case MACH_LOAD: e_load(E, x); break;
        case MACH_LOADARG: e_loadarg(E, x); break;
        case MACH_STORE: e_store(E, x); break;
        case MACH_ADD: e_arith(E, x, "addq"); break;
        case MACH_SUB: e_arith(E, x, "subq"); break;
        case MACH_AND: e_arith(E, x, "andq"); break;
        case MACH_OR: e_arith(E, x, "orq"); break;
        case MACH_XOR: e_arith(E, x, "xorq"); break;
        case MACH_MUL: e_mul(E, x); break;
        case MACH_SHL: e_shift(E, x, "shlq"); break;
        case MACH_SHR: e_shift(E, x, "shrq"); break;
        case MACH_SAR: e_shift(E, x, "sarq"); break;
        case MACH_X86_CQO: e_op0(E, "cqto"); break;
        case MACH_X86_IDIV: e_op1(E, "idivq", e_loc(E, x->arg[2], 64)); break;
        case MACH_CMPSET:
            e_cmp(E, x);
            e_setcc(E, x, e_cc(x->cc));
            break;
        case MACH_CMPBR:
            e_cmp(E, x);
            e_op1(E, (std::string("j") + e_cc(x->cc)).c_str(),
                e_label(E, x->label));
            break;
        case MACH_SEXT:
        case MACH_ZEXT:
            e_ext(E, x);
            break;
        case MACH_NEGF:
        case MACH_ABSF:
            e_fmask(E, x);
            break;
        case MACH_ADDF: e_farith(E, x, "add"); break;
        case MACH_SUBF: e_farith(E, x, "sub"); break;
        case MACH_MULF: e_farith(E, x, "mul"); break;
        case MACH_DIVF: e_farith(E, x, "div"); break;
        case MACH_FCMPSET: e_fcmpset(E, x); break;
        case MACH_FCMPBR: e_fcmpbr(E, x); break;
        case MACH_FLTOFINT:
        case MACH_INTOFFLT:
        case MACH_FLTCONV:
            e_conv(E, x);
            break;
        case MACH_CALL:
            e_op1(E, "call", std::string(x->sym) + "@PLT");
            break;
        case MACH_CALLIND:
            e_op1(E, "call", "*" + e_loc(E, x->arg[0], 64));
            break;
        case MACH_LABEL:
            *E->out += e_label(E, x->label) + ":\n";
            break;
        case MACH_JMP: e_op1(E, "jmp", e_label(E, x->label)); break;
        case MACH_RET: e_ret(E); break;
        case MACH_TRAP: e_op0(E, "ud2"); break;
        default: mach_fail(E->f, "amd64: unknown instruction"); break;
    }
}

static void e_lits(Amd64Emit *E) {
    char buf[64];
    if (E->lits.n == 0) return;
    *E->out += "\t.section .rodata\n";
    for (size_t k = 0; k < E->lits.n; k++) {
        const Amd64Lit *l = &E->lits.p[k];
        *E->out += l->size == 16 ? "\t.p2align 4\n"
            : (l->size == 8 ? "\t.p2align 3\n" : "\t.p2align 2\n");
        *E->out += ".LC" + e_num(l->label) + ":\n";
        if (l->size == 4) {
            snprintf(buf, sizeof(buf), "\t.long\t0x%llx\n",
                (unsigned long long)l->lo);
            *E->out += buf;
            continue;
        }
        snprintf(buf, sizeof(buf), "\t.quad\t0x%llx\n", (unsigned long long)l->lo);
        *E->out += buf;
        if (l->size == 16) {
            snprintf(buf, sizeof(buf), "\t.quad\t0x%llx\n",
                (unsigned long long)l->hi);
            *E->out += buf;
        }
    }
    *E->out += "\t.text\n";
}

void amd64_emit_begin(Amd64Unit *u, std::string &out) {
    u->nlabels = 0;
    u->nlits = 0;
    out += "\t.text\n";
}

bool amd64_emit_fun(Amd64Unit *u, MachFun *f, std::string &out) {
    Amd64Emit E;
    E.u = u;
    E.f = f;
    E.out = &out;
    E.lbase = u->nlabels;
    u->nlabels += f->nlabels;
    E.lits.reserve(*f->al, 8);

    int32_t nsaved = 0;
    for (int32_t p = 0; p < AMD64_XMM0; p++) {
        if ((f->used_callee >> p) & 1) nsaved++;
    }
    E.spill_off = f->outgoing;
    E.local_off = (f->outgoing + 8 * f->nslots + 15) / 16 * 16;
    E.save_off = E.local_off + f->locals;
    int32_t size = E.save_off + 8 * nsaved;
    E.frame = (size == 0 && !f->has_call) ? 0 : (size + 15) / 16 * 16 + 8;

    if (f->global) out += std::string("\t.globl\t") + f->name + "\n";
    out += std::string("\t.type\t") + f->name + ", @function\n";
    out += "\t.p2align 4\n";
    out += std::string(f->name) + ":\n";
    out += "\t.cfi_startproc\n";
    if (E.frame != 0) {
        e_op2(&E, "subq", "$" + e_num(E.frame), "%rsp");
        out += "\t.cfi_adjust_cfa_offset " + e_num(E.frame) + "\n";
        e_saves(&E, false);
    }
    for (size_t i = 0; i < f->ins.n && f->err == nullptr; i++) {
        e_ins(&E, &f->ins.p[i]);
    }
    out += "\t.cfi_endproc\n";
    out += std::string("\t.size\t") + f->name + ", .-" + f->name + "\n";
    e_lits(&E);
    return f->err == nullptr;
}

void amd64_emit_data(const CmmProg *p, std::string &out) {
    char buf[64];
    if (p->data.n == 0) return;
    out += "\t.data\n";
    for (size_t k = 0; k < p->data.n; k++) {
        const CmmData *d = &p->data.p[k];
        uint64_t bits = 0;
        switch (d->kind) {
            case CMM_DSYMBOL:
                if (d->global) out += std::string("\t.globl\t") + d->sym + "\n";
                out += std::string(d->sym) + ":\n";
                break;
            case CMM_DINT8: out += "\t.byte\t" + e_num(d->i) + "\n"; break;
            case CMM_DINT16: out += "\t.short\t" + e_num(d->i) + "\n"; break;
            case CMM_DINT32: out += "\t.long\t" + e_num(d->i) + "\n"; break;
            case CMM_DINT64: out += "\t.quad\t" + e_num(d->i) + "\n"; break;
            case CMM_DSINGLE:
            case CMM_DDOUBLE:
                bits = e_bits(d->f, d->kind == CMM_DSINGLE ? CMM_F32 : CMM_F64);
                snprintf(buf, sizeof(buf), "\t%s\t0x%llx\n",
                    d->kind == CMM_DSINGLE ? ".long" : ".quad",
                    (unsigned long long)bits);
                out += buf;
                break;
            case CMM_DADDRESS:
                out += std::string("\t.quad\t") + d->sym + "\n";
                break;
            case CMM_DSTRING:
                for (int64_t j = 0; j < d->i; j++) {
                    out += (j % 16 == 0) ? "\t.byte\t" : ", ";
                    out += e_num((unsigned char)d->sym[j]);
                    if (j % 16 == 15 || j == d->i - 1) out += "\n";
                }
                break;
            case CMM_DSKIP: out += "\t.zero\t" + e_num(d->i) + "\n"; break;
            case CMM_DALIGN: out += "\t.balign\t" + e_num(d->i) + "\n"; break;
            default: break;
        }
    }
}

void amd64_emit_end(std::string &out) {
    out += "\t.section .note.GNU-stack,\"\",@progbits\n";
}

}
