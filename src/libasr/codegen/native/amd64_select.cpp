#include <cstring>

#include <libasr/codegen/native/amd64.h>
#include <libasr/codegen/native/select.h>

namespace LCompilers {

static const int32_t amd64_int_args[6] = {
    AMD64_RDI, AMD64_RSI, AMD64_RDX, AMD64_RCX, AMD64_R8, AMD64_R9
};

enum {
    AMD64_NINTARGS = 6,
    AMD64_NFLTARGS = 8
};

struct Amd64Addr {
    int32_t base;
    int32_t index;
    uint8_t scale;
    bool frame;
    int32_t disp;
    const char *sym;
};

void amd64_target(MachTarget *t) {
    static const int32_t int_order[] = {
        AMD64_RAX, AMD64_RCX, AMD64_RDX, AMD64_RSI, AMD64_RDI, AMD64_R8,
        AMD64_R9, AMD64_RBX, AMD64_R12, AMD64_R13, AMD64_R14, AMD64_R15,
        AMD64_RBP
    };
    memset(t, 0, sizeof(*t));
    t->arch = MACH_AMD64;
    t->nphys = AMD64_NPHYS;
    for (int32_t p = 0; p < AMD64_NPHYS; p++) {
        t->cls[p] = p < AMD64_XMM0 ? MACH_CLS_INT : MACH_CLS_FLT;
    }
    t->norder[MACH_CLS_INT] = 13;
    for (int32_t k = 0; k < 13; k++) {
        t->order[MACH_CLS_INT][k] = int_order[k];
        t->allocatable |= (uint64_t)1 << int_order[k];
    }
    t->norder[MACH_CLS_FLT] = 14;
    for (int32_t k = 0; k < 14; k++) {
        t->order[MACH_CLS_FLT][k] = AMD64_XMM0 + k;
        t->allocatable |= (uint64_t)1 << (AMD64_XMM0 + k);
    }
    t->callee_saved = ((uint64_t)1 << AMD64_RBX) | ((uint64_t)1 << AMD64_RBP)
        | ((uint64_t)1 << AMD64_R12) | ((uint64_t)1 << AMD64_R13)
        | ((uint64_t)1 << AMD64_R14) | ((uint64_t)1 << AMD64_R15);
}

static bool amd64_imm32(const CmmFun *cf, int32_t n, int32_t *v) {
    const CmmNode *x = &cf->nodes.p[n];
    if (x->op != CMM_CONST_INT) return false;
    if (x->i < INT32_MIN || x->i > INT32_MAX) return false;
    *v = (int32_t)x->i;
    return true;
}

static bool amd64_scaled(const CmmFun *cf, int32_t n, int32_t *index,
        uint8_t *scale) {
    const CmmNode *x = &cf->nodes.p[n];
    if (x->op != CMM_LSL && x->op != CMM_MULI) return false;
    const CmmNode *c = &cf->nodes.p[x->b];
    if (c->op != CMM_CONST_INT) return false;
    if (x->op == CMM_LSL && c->i >= 1 && c->i <= 3) {
        *index = x->a;
        *scale = (uint8_t)(1 << c->i);
        return true;
    }
    if (x->op == CMM_MULI && (c->i == 2 || c->i == 4 || c->i == 8)) {
        *index = x->a;
        *scale = (uint8_t)c->i;
        return true;
    }
    return false;
}

static void amd64_addr(const Sel *S, int32_t n, Amd64Addr *A) {
    const CmmFun *cf = S->cf;
    A->base = -1;
    A->index = -1;
    A->scale = 1;
    A->frame = false;
    A->disp = 0;
    A->sym = nullptr;
    const CmmNode *x = &cf->nodes.p[n];
    if (x->op == CMM_ADDI && amd64_imm32(cf, x->b, &A->disp)) {
        n = x->a;
        x = &cf->nodes.p[n];
    }
    if (x->op == CMM_CONST_SYM) {
        A->sym = x->sym;
        return;
    }
    if (x->op == CMM_SLOT) {
        int64_t disp = (int64_t)A->disp + S->slot_off.p[x->a];
        if (disp >= 0 && disp <= INT32_MAX / 2) {
            A->frame = true;
            A->disp = (int32_t)disp;
            return;
        }
    }
    if (x->op == CMM_ADDI) {
        A->base = x->a;
        if (!amd64_scaled(cf, x->b, &A->index, &A->scale)) A->index = x->b;
        return;
    }
    A->base = n;
}

static void amd64_mark_addr(Sel *S, const Amd64Addr *A) {
    if (A->base >= 0) S->need.p[A->base] = 1;
    if (A->index >= 0) S->need.p[A->index] = 1;
}

static void amd64_set_addr(Sel *S, MachIns *x, const Amd64Addr *A) {
    x->arg[0] = A->base >= 0 ? S->nreg.p[A->base] : -1;
    if (A->frame) {
        x->arg[0] = AMD64_RSP;
        x->flags |= MACH_FRAME;
    }
    x->arg[1] = A->index >= 0 ? S->nreg.p[A->index] : -1;
    x->scale = A->scale;
    x->disp = A->disp;
    x->sym = A->sym;
}

static bool amd64_commutes(uint8_t op) {
    return op == CMM_ADDI || op == CMM_MULI || op == CMM_AND || op == CMM_OR
        || op == CMM_XOR || op == CMM_CMPI || op == CMM_CMPU;
}

static bool amd64_imm_form(const CmmFun *cf, const CmmNode *x, int32_t *kid,
        int32_t *imm, bool *swapped) {
    *swapped = false;
    if (x->op == CMM_LSL || x->op == CMM_LSR || x->op == CMM_ASR) {
        const CmmNode *c = &cf->nodes.p[x->b];
        if (c->op != CMM_CONST_INT) return false;
        *kid = x->a;
        *imm = (int32_t)(c->i & 63);
        return true;
    }
    if (x->op == CMM_DIVI || x->op == CMM_MODI) return false;
    if (amd64_imm32(cf, x->b, imm)) {
        *kid = x->a;
        return true;
    }
    if (amd64_commutes(x->op) && amd64_imm32(cf, x->a, imm)) {
        *kid = x->b;
        *swapped = true;
        return true;
    }
    return false;
}

static uint8_t amd64_cc(uint8_t op, uint8_t cmp) {
    static const uint8_t s[] = {
        MACH_EQ, MACH_NE, MACH_LT, MACH_LE, MACH_GT, MACH_GE
    };
    static const uint8_t u[] = {
        MACH_EQ, MACH_NE, MACH_ULT, MACH_ULE, MACH_UGT, MACH_UGE
    };
    return op == CMM_CMPU ? u[cmp] : s[cmp];
}

static uint8_t amd64_cc_swap(uint8_t cc) {
    static const uint8_t t[] = {
        MACH_EQ, MACH_NE, MACH_GT, MACH_GE, MACH_LT, MACH_LE,
        MACH_UGT, MACH_UGE, MACH_ULT, MACH_ULE
    };
    return t[cc];
}

static uint8_t amd64_cc_not(uint8_t cc) {
    static const uint8_t t[] = {
        MACH_NE, MACH_EQ, MACH_GE, MACH_GT, MACH_LE, MACH_LT,
        MACH_UGE, MACH_UGT, MACH_ULE, MACH_ULT
    };
    return t[cc];
}

void amd64_sel_mark(Sel *S, int32_t n) {
    const CmmFun *cf = S->cf;
    const CmmNode *x = &cf->nodes.p[n];
    Amd64Addr A;
    int32_t kid = -1;
    int32_t imm = 0;
    bool swapped = false;
    switch (x->op) {
        case CMM_CONST_INT:
        case CMM_CONST_FLT:
        case CMM_CONST_SYM:
        case CMM_VAR:
            break;
        case CMM_SLOT:
            break;
        case CMM_LOAD:
            amd64_addr(S, x->a, &A);
            amd64_mark_addr(S, &A);
            break;
        case CMM_ADDI:
        case CMM_SUBI:
        case CMM_MULI:
        case CMM_DIVI:
        case CMM_MODI:
        case CMM_AND:
        case CMM_OR:
        case CMM_XOR:
        case CMM_LSL:
        case CMM_LSR:
        case CMM_ASR:
        case CMM_CMPI:
        case CMM_CMPU:
            if (amd64_imm_form(cf, x, &kid, &imm, &swapped)) {
                S->need.p[kid] = 1;
            } else {
                S->need.p[x->a] = 1;
                S->need.p[x->b] = 1;
            }
            break;
        case CMM_ADDF:
        case CMM_SUBF:
        case CMM_MULF:
        case CMM_DIVF:
        case CMM_CMPF:
            S->need.p[x->a] = 1;
            S->need.p[x->b] = 1;
            break;
        case CMM_CALL:
        case CMM_CALLIND:
            for (int32_t k = 0; k < x->b; k++) {
                S->need.p[cf->args.p[x->a + k]] = 1;
            }
            break;
        default:
            S->need.p[x->a] = 1;
            break;
    }
}

static uint8_t amd64_binop(uint8_t op) {
    switch (op) {
        case CMM_ADDI: return MACH_ADD;
        case CMM_SUBI: return MACH_SUB;
        case CMM_MULI: return MACH_MUL;
        case CMM_AND: return MACH_AND;
        case CMM_OR: return MACH_OR;
        case CMM_XOR: return MACH_XOR;
        case CMM_LSL: return MACH_SHL;
        case CMM_LSR: return MACH_SHR;
        case CMM_ASR: return MACH_SAR;
        case CMM_ADDF: return MACH_ADDF;
        case CMM_SUBF: return MACH_SUBF;
        case CMM_MULF: return MACH_MULF;
        default: return MACH_DIVF;
    }
}

static void amd64_sel_binary(Sel *S, int32_t n) {
    const CmmFun *cf = S->cf;
    const CmmNode *x = &cf->nodes.p[n];
    MachFun *mf = S->mf;
    int32_t kid = -1;
    int32_t imm = 0;
    bool swapped = false;
    int32_t r = mach_newreg(mf, x->ty);
    S->nreg.p[n] = r;
    if (x->ty == CMM_INT && amd64_imm_form(cf, x, &kid, &imm, &swapped)) {
        sel_move(S, S->nreg.p[kid], r);
        MachIns *m = mach_push(mf, amd64_binop(x->op));
        m->res = r;
        m->arg[0] = r;
        m->flags = MACH_IMM;
        m->imm = imm;
        return;
    }
    sel_move(S, S->nreg.p[x->a], r);
    int32_t b = S->nreg.p[x->b];
    if (x->op == CMM_LSL || x->op == CMM_LSR || x->op == CMM_ASR) {
        sel_move(S, b, AMD64_RCX);
        b = AMD64_RCX;
    }
    MachIns *m = mach_push(mf, amd64_binop(x->op));
    m->res = r;
    m->arg[0] = r;
    m->arg[1] = b;
    m->ty = x->ty;
}

static void amd64_sel_div(Sel *S, int32_t n) {
    const CmmNode *x = &S->cf->nodes.p[n];
    MachFun *mf = S->mf;
    bool rem = x->op == CMM_MODI;
    sel_move(S, S->nreg.p[x->a], AMD64_RAX);
    MachIns *m = mach_push(mf, MACH_X86_CQO);
    m->res = AMD64_RDX;
    m->arg[0] = AMD64_RAX;
    m = mach_push(mf, MACH_X86_IDIV);
    m->arg[0] = AMD64_RAX;
    m->arg[1] = AMD64_RDX;
    m->arg[2] = S->nreg.p[x->b];
    m->res = rem ? AMD64_RDX : AMD64_RAX;
    m->clob = (uint64_t)1 << (rem ? AMD64_RAX : AMD64_RDX);
    int32_t r = mach_newreg(mf, CMM_INT);
    S->nreg.p[n] = r;
    sel_move(S, rem ? AMD64_RDX : AMD64_RAX, r);
}

static void amd64_set_cmp(Sel *S, MachIns *m, const CmmNode *x, bool negate) {
    const CmmFun *cf = S->cf;
    int32_t kid = -1;
    int32_t imm = 0;
    bool swapped = false;
    uint8_t cc = amd64_cc(x->op, x->aux);
    if (amd64_imm_form(cf, x, &kid, &imm, &swapped)) {
        m->arg[0] = S->nreg.p[kid];
        m->flags = MACH_IMM;
        m->imm = imm;
        if (swapped) cc = amd64_cc_swap(cc);
    } else {
        m->arg[0] = S->nreg.p[x->a];
        m->arg[1] = S->nreg.p[x->b];
    }
    m->cc = negate ? amd64_cc_not(cc) : cc;
}

static void amd64_set_fcmp(Sel *S, MachIns *m, const CmmNode *x) {
    int32_t a = S->nreg.p[x->a];
    int32_t b = S->nreg.p[x->b];
    uint8_t cmp = x->aux;
    if (cmp == CMM_LT || cmp == CMM_LE) {
        int32_t t = a;
        a = b;
        b = t;
        cmp = cmp == CMM_LT ? CMM_GT : CMM_GE;
    }
    m->arg[0] = a;
    m->arg[1] = b;
    m->cc = amd64_cc(CMM_CMPI, cmp);
    m->ty = S->cf->nodes.p[x->a].ty;
}

static void amd64_sel_call(Sel *S, int32_t n) {
    const CmmFun *cf = S->cf;
    const CmmNode *x = &cf->nodes.p[n];
    MachFun *mf = S->mf;
    int32_t first = x->op == CMM_CALLIND ? 1 : 0;
    int32_t nint = 0;
    int32_t nflt = 0;
    int32_t nstk = 0;
    for (int32_t k = first; k < x->b; k++) {
        int32_t e = cf->args.p[x->a + k];
        bool isint = cf->nodes.p[e].ty == CMM_INT;
        if (isint && nint < AMD64_NINTARGS) {
            nint++;
        } else if (!isint && nflt < AMD64_NFLTARGS) {
            nflt++;
        } else {
            MachIns *m = mach_push(mf, MACH_STORE);
            m->arg[0] = AMD64_RSP;
            m->arg[2] = S->nreg.p[e];
            m->disp = 8 * nstk;
            m->chunk = isint ? CMM_W64
                : (cf->nodes.p[e].ty == CMM_F32 ? CMM_SINGLE : CMM_DOUBLE);
            nstk++;
        }
    }
    if (8 * nstk > mf->outgoing) mf->outgoing = 8 * nstk;

    int32_t ext_lo = (int32_t)mf->ext.n;
    nint = 0;
    nflt = 0;
    for (int32_t k = first; k < x->b; k++) {
        int32_t e = cf->args.p[x->a + k];
        bool isint = cf->nodes.p[e].ty == CMM_INT;
        int32_t dst = -1;
        if (isint && nint < AMD64_NINTARGS) {
            dst = amd64_int_args[nint++];
        } else if (!isint && nflt < AMD64_NFLTARGS) {
            dst = AMD64_XMM0 + nflt++;
        }
        if (dst < 0) continue;
        sel_move(S, S->nreg.p[e], dst);
        mf->ext.push_back(*mf->al, dst);
    }
    if (x->aux) {
        MachIns *m = mach_push(mf, MACH_CONST_INT);
        m->res = AMD64_RAX;
        m->imm = nflt;
        mf->ext.push_back(*mf->al, AMD64_RAX);
    }

    MachIns *m = mach_push(mf, x->op == CMM_CALL ? MACH_CALL : MACH_CALLIND);
    if (x->op == CMM_CALL) {
        m->sym = x->sym;
    } else {
        m->arg[0] = S->nreg.p[cf->args.p[x->a]];
    }
    m->ext_lo = ext_lo;
    m->ext_n = (int32_t)mf->ext.n - ext_lo;
    m->clob = mf->target->allocatable & ~mf->target->callee_saved;
    mf->has_call = true;
    if (x->ty == CMM_VOID) return;
    int32_t src = x->ty == CMM_INT ? AMD64_RAX : AMD64_XMM0;
    m->res = src;
    int32_t r = mach_newreg(mf, x->ty);
    S->nreg.p[n] = r;
    sel_move(S, src, r);
}

void amd64_sel_node(Sel *S, int32_t n) {
    const CmmFun *cf = S->cf;
    const CmmNode *x = &cf->nodes.p[n];
    MachFun *mf = S->mf;
    MachIns *m = nullptr;
    Amd64Addr A;
    int32_t r = -1;
    switch (x->op) {
        case CMM_CONST_INT:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_CONST_INT);
            m->res = r;
            m->imm = x->i;
            break;
        case CMM_CONST_FLT:
            r = mach_newreg(mf, x->ty);
            m = mach_push(mf, MACH_CONST_FLT);
            m->res = r;
            m->f = x->f;
            m->ty = x->ty;
            break;
        case CMM_CONST_SYM:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_CONST_SYM);
            m->res = r;
            m->sym = x->sym;
            break;
        case CMM_VAR:
            r = S->vreg.p[x->a];
            break;
        case CMM_SLOT:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_FRAMEADDR);
            m->res = r;
            m->disp = S->slot_off.p[x->a];
            break;
        case CMM_LOAD:
            amd64_addr(S, x->a, &A);
            r = mach_newreg(mf, x->ty);
            m = mach_push(mf, MACH_LOAD);
            amd64_set_addr(S, m, &A);
            m->res = r;
            m->chunk = x->aux;
            break;
        case CMM_DIVI:
        case CMM_MODI:
            amd64_sel_div(S, n);
            return;
        case CMM_CMPI:
        case CMM_CMPU:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_CMPSET);
            amd64_set_cmp(S, m, x, false);
            m->res = r;
            break;
        case CMM_CMPF:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_FCMPSET);
            amd64_set_fcmp(S, m, x);
            m->res = r;
            break;
        case CMM_SEXT:
        case CMM_ZEXT:
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, x->op == CMM_SEXT ? MACH_SEXT : MACH_ZEXT);
            m->res = r;
            m->arg[0] = S->nreg.p[x->a];
            m->imm = x->aux;
            break;
        case CMM_NEGF:
        case CMM_ABSF:
            r = mach_newreg(mf, x->ty);
            sel_move(S, S->nreg.p[x->a], r);
            m = mach_push(mf, x->op == CMM_NEGF ? MACH_NEGF : MACH_ABSF);
            m->res = r;
            m->arg[0] = r;
            m->ty = x->ty;
            break;
        case CMM_FLTOFINT:
        case CMM_INTOFFLT:
        case CMM_FLTCONV:
            r = mach_newreg(mf, x->ty);
            m = mach_push(mf, x->op == CMM_FLTOFINT ? MACH_FLTOFINT
                : (x->op == CMM_INTOFFLT ? MACH_INTOFFLT : MACH_FLTCONV));
            m->res = r;
            m->arg[0] = S->nreg.p[x->a];
            m->ty = x->op == CMM_INTOFFLT ? cf->nodes.p[x->a].ty : x->ty;
            break;
        case CMM_TMPADDR:
            m = mach_push(mf, MACH_STORE);
            m->arg[0] = AMD64_RSP;
            m->arg[2] = S->nreg.p[x->a];
            m->flags = MACH_FRAME;
            m->disp = S->slot_off.p[x->b];
            m->chunk = x->aux;
            r = mach_newreg(mf, CMM_INT);
            m = mach_push(mf, MACH_FRAMEADDR);
            m->res = r;
            m->disp = S->slot_off.p[x->b];
            break;
        case CMM_CALL:
        case CMM_CALLIND:
            amd64_sel_call(S, n);
            return;
        default:
            amd64_sel_binary(S, n);
            return;
    }
    S->nreg.p[n] = r;
}

void amd64_sel_params(Sel *S) {
    const CmmFun *cf = S->cf;
    MachFun *mf = S->mf;
    int32_t nint = 0;
    int32_t nflt = 0;
    int32_t nstk = 0;
    for (int32_t v = 0; v < cf->nparams; v++) {
        bool isint = cf->vars.p[v].ty == CMM_INT;
        if (isint && nint < AMD64_NINTARGS) {
            sel_move(S, amd64_int_args[nint++], S->vreg.p[v]);
        } else if (!isint && nflt < AMD64_NFLTARGS) {
            sel_move(S, AMD64_XMM0 + nflt++, S->vreg.p[v]);
        } else {
            MachIns *m = mach_push(mf, MACH_LOADARG);
            m->res = S->vreg.p[v];
            m->imm = 8 * nstk++;
        }
    }
}

void amd64_sel_store(Sel *S, const CmmStmt *st) {
    const CmmFun *cf = S->cf;
    Amd64Addr A;
    int32_t imm = 0;
    amd64_addr(S, st->a, &A);
    amd64_mark_addr(S, &A);
    bool isimm = cmm_chunk_type(st->chunk) == CMM_INT
        && amd64_imm32(cf, st->b, &imm);
    if (!isimm) S->need.p[st->b] = 1;
    sel_exprs(S, st);
    MachIns *m = mach_push(S->mf, MACH_STORE);
    amd64_set_addr(S, m, &A);
    m->chunk = st->chunk;
    if (isimm) {
        m->flags |= MACH_IMM;
        m->imm = imm;
    } else {
        m->arg[2] = S->nreg.p[st->b];
    }
}

void amd64_sel_cond(Sel *S, const CmmStmt *st, int32_t label) {
    const CmmFun *cf = S->cf;
    const CmmNode *x = &cf->nodes.p[st->a];
    MachIns *m = nullptr;
    if (x->op == CMM_CMPI || x->op == CMM_CMPU || x->op == CMM_CMPF) {
        amd64_sel_mark(S, st->a);
        sel_exprs(S, st);
        if (x->op == CMM_CMPF) {
            m = mach_push(S->mf, MACH_FCMPBR);
            amd64_set_fcmp(S, m, x);
            m->flags |= MACH_NEGATE;
        } else {
            m = mach_push(S->mf, MACH_CMPBR);
            amd64_set_cmp(S, m, x, true);
        }
        m->label = label;
        return;
    }
    S->need.p[st->a] = 1;
    sel_exprs(S, st);
    m = mach_push(S->mf, MACH_CMPBR);
    m->arg[0] = S->nreg.p[st->a];
    m->flags = MACH_IMM;
    m->imm = 0;
    m->cc = MACH_EQ;
    m->label = label;
}

void amd64_sel_return(Sel *S, const CmmStmt *st) {
    MachFun *mf = S->mf;
    int32_t dst = -1;
    if (st->a >= 0) {
        S->need.p[st->a] = 1;
        sel_exprs(S, st);
        dst = S->cf->nodes.p[st->a].ty == CMM_INT ? AMD64_RAX : AMD64_XMM0;
        sel_move(S, S->nreg.p[st->a], dst);
    }
    MachIns *m = mach_push(mf, MACH_RET);
    m->ext_lo = (int32_t)mf->ext.n;
    if (dst >= 0) {
        mf->ext.push_back(*mf->al, dst);
        m->ext_n = 1;
    }
}

}
