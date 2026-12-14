#include <libasr/codegen/native/select.h>

namespace LCompilers {

enum {
    SEL_IF,
    SEL_ELSE,
    SEL_CATCH
};

static void arch_params(Sel *S) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_params(S); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

static void arch_mark(Sel *S, int32_t n) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_mark(S, n); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

static void arch_node(Sel *S, int32_t n) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_node(S, n); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

static void arch_store(Sel *S, const CmmStmt *st) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_store(S, st); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

static void arch_cond(Sel *S, const CmmStmt *st, int32_t label) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_cond(S, st, label); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

static void arch_return(Sel *S, const CmmStmt *st) {
    switch (S->mf->target->arch) {
        case MACH_AMD64: amd64_sel_return(S, st); break;
        default: mach_fail(S->mf, "select: unsupported architecture"); break;
    }
}

void sel_exprs(Sel *S, const CmmStmt *st) {
    const CmmFun *cf = S->cf;
    for (int32_t n = st->hi - 1; n >= st->lo; n--) {
        uint8_t op = cf->nodes.p[n].op;
        if (op == CMM_CALL || op == CMM_CALLIND) S->need.p[n] = 1;
        if (S->need.p[n]) arch_mark(S, n);
    }
    for (int32_t n = st->lo; n < st->hi; n++) {
        if (S->need.p[n]) arch_node(S, n);
    }
}

void sel_move(Sel *S, int32_t src, int32_t dst) {
    MachIns *x = mach_push(S->mf, MACH_MOVE);
    x->res = dst;
    x->arg[0] = src;
}

static void sel_label(Sel *S, int32_t label) {
    MachIns *x = mach_push(S->mf, MACH_LABEL);
    x->label = label;
}

static void sel_jump(Sel *S, int32_t label) {
    MachIns *x = mach_push(S->mf, MACH_JMP);
    x->label = label;
}

static void sel_stmt(Sel *S, const CmmStmt *st) {
    MachFun *mf = S->mf;
    SelOpen o;
    switch (st->kind) {
        case CMM_ASSIGN:
            S->need.p[st->b] = 1;
            sel_exprs(S, st);
            sel_move(S, S->nreg.p[st->b], S->vreg.p[st->a]);
            break;
        case CMM_STORE:
            arch_store(S, st);
            break;
        case CMM_EXPR:
            S->need.p[st->a] = 1;
            sel_exprs(S, st);
            break;
        case CMM_IF:
            o.kind = SEL_IF;
            o.else_label = mach_newlabel(mf);
            o.end_label = mach_newlabel(mf);
            arch_cond(S, st, o.else_label);
            S->open.push_back(*S->al, o);
            break;
        case CMM_ELSE:
            o = S->open.p[S->open.n - 1];
            sel_jump(S, o.end_label);
            sel_label(S, o.else_label);
            S->open.p[S->open.n - 1].kind = SEL_ELSE;
            break;
        case CMM_CATCH:
            o.kind = SEL_CATCH;
            o.else_label = -1;
            o.end_label = mach_newlabel(mf);
            S->open.push_back(*S->al, o);
            break;
        case CMM_HANDLER:
            sel_jump(S, S->open.p[S->open.n - 1].end_label);
            sel_label(S, st->a);
            break;
        case CMM_END:
            o = S->open.p[S->open.n - 1];
            S->open.n--;
            if (o.kind == SEL_IF) sel_label(S, o.else_label);
            sel_label(S, o.end_label);
            break;
        case CMM_EXIT:
            sel_jump(S, st->a);
            break;
        case CMM_RETURN:
            arch_return(S, st);
            break;
        default:
            mach_fail(mf, "select: unknown statement");
            break;
    }
}

bool mach_select(Allocator &al, const MachTarget *target, const CmmFun *cf,
        MachFun **out) {
    MachFun *mf = mach_fun(al, target, cf->name, cf->global);
    *out = mf;
    if (cf->err != nullptr || cf->open.n != 0) {
        mach_fail(mf, cf->err != nullptr ? cf->err : "cmm: unclosed if or catch");
        return false;
    }
    Sel S;
    S.al = &al;
    S.cf = cf;
    S.mf = mf;
    S.nreg.reserve(al, cf->nodes.n);
    S.need.reserve(al, cf->nodes.n);
    for (size_t n = 0; n < cf->nodes.n; n++) {
        S.nreg.push_back(al, -1);
        S.need.push_back(al, 0);
    }
    S.vreg.reserve(al, cf->vars.n);
    for (size_t v = 0; v < cf->vars.n; v++) {
        S.vreg.push_back(al, mach_newreg(mf, cf->vars.p[v].ty));
    }
    S.open.reserve(al, 8);
    S.slot_off.reserve(al, cf->slots.n);
    int64_t locals = 0;
    for (size_t k = 0; k < cf->slots.n; k++) {
        int64_t align = cf->slots.p[k].align;
        locals = (locals + align - 1) / align * align;
        S.slot_off.push_back(al, (int32_t)locals);
        locals += cf->slots.p[k].size;
        if (locals > INT32_MAX / 2) {
            mach_fail(mf, "select: stack frame too large");
            return false;
        }
    }
    mf->locals = (int32_t)((locals + 15) / 16 * 16);
    mf->nlabels = cf->nlabels;

    arch_params(&S);
    for (size_t k = 0; k < cf->stmts.n && mf->err == nullptr; k++) {
        sel_stmt(&S, &cf->stmts.p[k]);
    }
    if (cf->ret == CMM_VOID) {
        CmmStmt st;
        st.kind = CMM_RETURN;
        st.chunk = 0;
        st.a = -1;
        st.b = -1;
        st.lo = (int32_t)cf->nodes.n;
        st.hi = st.lo;
        arch_return(&S, &st);
    } else {
        mach_push(mf, MACH_TRAP);
    }
    mach_prune(mf);
    return mf->err == nullptr;
}

}
