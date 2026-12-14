#include <cstdio>
#include <cstring>

#include <libasr/codegen/native/cmm.h>

namespace LCompilers {

enum {
    CMM_OPEN_IF = 1,
    CMM_OPEN_ELSE = 2,
    CMM_OPEN_CATCH = 3,
    CMM_OPEN_HANDLER = 4
};

static const char *cmm_strdup(Allocator &al, const char *s, size_t len) {
    char *p = al.allocate<char>(len + 1);
    memcpy(p, s, len);
    p[len] = '\0';
    return p;
}

static int32_t cmm_fail(CmmFun *f, const char *msg) {
    if (f->err == nullptr) f->err = msg;
    return -1;
}

CmmProg *cmm_prog(Allocator &al) {
    CmmProg *p = al.allocate<CmmProg>(1);
    p->al = &al;
    p->funs.reserve(al, 8);
    p->data.reserve(al, 16);
    return p;
}

CmmFun *cmm_fun(CmmProg *p, const char *name, CmmType ret, bool global) {
    Allocator &al = *p->al;
    CmmFun *f = al.allocate<CmmFun>(1);
    f->al = p->al;
    f->name = cmm_strdup(al, name, strlen(name));
    f->global = global;
    f->ret = ret;
    f->nparams = 0;
    f->nlabels = 0;
    f->stmt_lo = 0;
    f->vars.reserve(al, 8);
    f->slots.reserve(al, 8);
    f->nodes.reserve(al, 64);
    f->args.reserve(al, 16);
    f->stmts.reserve(al, 32);
    f->open.reserve(al, 8);
    f->err = nullptr;
    p->funs.push_back(al, f);
    return f;
}

bool cmm_done(CmmFun *f) {
    if (f->open.n != 0) cmm_fail(f, "cmm: unclosed if or catch");
    if ((size_t)f->stmt_lo != f->nodes.n) {
        cmm_fail(f, "cmm: expression not attached to a statement");
    }
    return f->err == nullptr;
}

static int32_t cmm_newvar(CmmFun *f, CmmType ty, const char *name) {
    if (ty == CMM_VOID) return cmm_fail(f, "cmm: void variable");
    CmmVar v;
    v.ty = ty;
    v.name = cmm_strdup(*f->al, name, strlen(name));
    f->vars.push_back(*f->al, v);
    return (int32_t)f->vars.n - 1;
}

int32_t cmm_param(CmmFun *f, CmmType ty, const char *name) {
    if ((size_t)f->nparams != f->vars.n) {
        return cmm_fail(f, "cmm: parameter declared after a local");
    }
    int32_t v = cmm_newvar(f, ty, name);
    if (v >= 0) f->nparams++;
    return v;
}

int32_t cmm_local(CmmFun *f, CmmType ty, const char *name) {
    return cmm_newvar(f, ty, name);
}

int32_t cmm_label(CmmFun *f) {
    return f->nlabels++;
}

int32_t cmm_newslot(CmmFun *f, int64_t size, int32_t align) {
    bool pow2 = align > 0 && (align & (align - 1)) == 0;
    if (size <= 0 || !pow2 || align > 16) {
        return cmm_fail(f, "cmm: bad stack slot");
    }
    CmmSlot s;
    s.size = size;
    s.align = align;
    f->slots.push_back(*f->al, s);
    return (int32_t)f->slots.n - 1;
}

CmmType cmm_chunk_type(uint8_t chunk) {
    if (chunk == CMM_SINGLE) return CMM_F32;
    if (chunk == CMM_DOUBLE) return CMM_F64;
    return CMM_INT;
}

static bool cmm_use(CmmFun *f, int32_t n) {
    if (n < f->stmt_lo || (size_t)n >= f->nodes.n) {
        cmm_fail(f, "cmm: operand does not belong to this statement");
        return false;
    }
    if (f->nodes.p[n].used) {
        cmm_fail(f, "cmm: expression used twice");
        return false;
    }
    f->nodes.p[n].used = 1;
    return true;
}

static int32_t cmm_push(CmmFun *f, uint8_t op, uint8_t ty, uint8_t aux,
        int32_t a, int32_t b) {
    CmmNode n;
    n.op = op;
    n.ty = ty;
    n.aux = aux;
    n.used = 0;
    n.a = a;
    n.b = b;
    n.i = 0;
    n.f = 0.0;
    n.sym = nullptr;
    f->nodes.push_back(*f->al, n);
    return (int32_t)f->nodes.n - 1;
}

static uint8_t cmm_ty(const CmmFun *f, int32_t n) {
    return f->nodes.p[n].ty;
}

static bool cmm_isflt(uint8_t ty) {
    return ty == CMM_F32 || ty == CMM_F64;
}

int32_t cmm_int(CmmFun *f, int64_t i) {
    int32_t n = cmm_push(f, CMM_CONST_INT, CMM_INT, 0, -1, -1);
    f->nodes.p[n].i = i;
    return n;
}

int32_t cmm_flt(CmmFun *f, CmmType ty, double x) {
    if (!cmm_isflt(ty)) return cmm_fail(f, "cmm: float constant type");
    int32_t n = cmm_push(f, CMM_CONST_FLT, ty, 0, -1, -1);
    f->nodes.p[n].f = x;
    return n;
}

int32_t cmm_sym(CmmFun *f, const char *sym) {
    int32_t n = cmm_push(f, CMM_CONST_SYM, CMM_INT, 0, -1, -1);
    f->nodes.p[n].sym = cmm_strdup(*f->al, sym, strlen(sym));
    return n;
}

int32_t cmm_var(CmmFun *f, int32_t var) {
    if (var < 0 || (size_t)var >= f->vars.n) {
        return cmm_fail(f, "cmm: unknown variable");
    }
    return cmm_push(f, CMM_VAR, f->vars.p[var].ty, 0, var, -1);
}

int32_t cmm_slot(CmmFun *f, int32_t slot) {
    if (slot < 0 || (size_t)slot >= f->slots.n) {
        return cmm_fail(f, "cmm: unknown stack slot");
    }
    return cmm_push(f, CMM_SLOT, CMM_INT, 0, slot, -1);
}

int32_t cmm_load(CmmFun *f, CmmChunk chunk, int32_t addr) {
    if (!cmm_use(f, addr)) return -1;
    if (cmm_ty(f, addr) != CMM_INT) return cmm_fail(f, "cmm: load address type");
    return cmm_push(f, CMM_LOAD, cmm_chunk_type(chunk), chunk, addr, -1);
}

int32_t cmm_op1(CmmFun *f, CmmOp op, int32_t a) {
    if (op != CMM_NEGF && op != CMM_ABSF) {
        return cmm_fail(f, "cmm: not a unary operation");
    }
    if (!cmm_use(f, a)) return -1;
    if (!cmm_isflt(cmm_ty(f, a))) return cmm_fail(f, "cmm: operand type");
    return cmm_push(f, op, cmm_ty(f, a), 0, a, -1);
}

int32_t cmm_op2(CmmFun *f, CmmOp op, int32_t a, int32_t b) {
    bool isint = op >= CMM_ADDI && op <= CMM_ASR;
    bool isflt = op >= CMM_ADDF && op <= CMM_DIVF;
    if (!isint && !isflt) return cmm_fail(f, "cmm: not a binary operation");
    if (!cmm_use(f, a) || !cmm_use(f, b)) return -1;
    uint8_t ta = cmm_ty(f, a);
    if (ta != cmm_ty(f, b)) return cmm_fail(f, "cmm: operand types differ");
    if (isint && ta != CMM_INT) return cmm_fail(f, "cmm: operand type");
    if (isflt && !cmm_isflt(ta)) return cmm_fail(f, "cmm: operand type");
    return cmm_push(f, op, ta, 0, a, b);
}

int32_t cmm_cmp(CmmFun *f, CmmOp op, CmmCmp cmp, int32_t a, int32_t b) {
    if (op != CMM_CMPI && op != CMM_CMPU && op != CMM_CMPF) {
        return cmm_fail(f, "cmm: not a comparison");
    }
    if (!cmm_use(f, a) || !cmm_use(f, b)) return -1;
    uint8_t ta = cmm_ty(f, a);
    if (ta != cmm_ty(f, b)) return cmm_fail(f, "cmm: operand types differ");
    if (op == CMM_CMPF && !cmm_isflt(ta)) return cmm_fail(f, "cmm: operand type");
    if (op != CMM_CMPF && ta != CMM_INT) return cmm_fail(f, "cmm: operand type");
    return cmm_push(f, op, CMM_INT, cmp, a, b);
}

int32_t cmm_ext(CmmFun *f, CmmOp op, int32_t bits, int32_t a) {
    if (op != CMM_SEXT && op != CMM_ZEXT) {
        return cmm_fail(f, "cmm: not an extension");
    }
    if (bits != 8 && bits != 16 && bits != 32) {
        return cmm_fail(f, "cmm: extension width");
    }
    if (!cmm_use(f, a)) return -1;
    if (cmm_ty(f, a) != CMM_INT) return cmm_fail(f, "cmm: operand type");
    return cmm_push(f, op, CMM_INT, (uint8_t)bits, a, -1);
}

int32_t cmm_conv(CmmFun *f, CmmOp op, CmmType ty, int32_t a) {
    if (!cmm_use(f, a)) return -1;
    uint8_t ta = cmm_ty(f, a);
    bool ok = false;
    if (op == CMM_FLTOFINT) ok = ta == CMM_INT && cmm_isflt(ty);
    if (op == CMM_INTOFFLT) ok = cmm_isflt(ta) && ty == CMM_INT;
    if (op == CMM_FLTCONV) ok = cmm_isflt(ta) && cmm_isflt(ty) && ta != ty;
    if (!ok) return cmm_fail(f, "cmm: conversion types");
    return cmm_push(f, op, ty, 0, a, -1);
}

int32_t cmm_tmpaddr(CmmFun *f, CmmChunk chunk, int32_t slot, int32_t e) {
    if (slot < 0 || (size_t)slot >= f->slots.n) {
        return cmm_fail(f, "cmm: unknown stack slot");
    }
    if (!cmm_use(f, e)) return -1;
    if (cmm_ty(f, e) != cmm_chunk_type(chunk)) {
        return cmm_fail(f, "cmm: store type");
    }
    return cmm_push(f, CMM_TMPADDR, CMM_INT, chunk, e, slot);
}

static int32_t cmm_pusharg(CmmFun *f, int32_t e) {
    if (!cmm_use(f, e)) return -1;
    if (cmm_ty(f, e) == CMM_VOID) return cmm_fail(f, "cmm: void argument");
    f->args.push_back(*f->al, e);
    return 0;
}

int32_t cmm_call(CmmFun *f, const char *sym, CmmType ret,
        const int32_t *args, int32_t nargs, bool variadic) {
    int32_t first = (int32_t)f->args.n;
    for (int32_t k = 0; k < nargs; k++) {
        if (cmm_pusharg(f, args[k]) < 0) return -1;
    }
    int32_t n = cmm_push(f, CMM_CALL, ret, variadic ? 1 : 0, first, nargs);
    f->nodes.p[n].sym = cmm_strdup(*f->al, sym, strlen(sym));
    return n;
}

int32_t cmm_callind(CmmFun *f, int32_t fn, CmmType ret,
        const int32_t *args, int32_t nargs, bool variadic) {
    int32_t first = (int32_t)f->args.n;
    if (cmm_pusharg(f, fn) < 0) return -1;
    if (cmm_ty(f, fn) != CMM_INT) return cmm_fail(f, "cmm: callee type");
    for (int32_t k = 0; k < nargs; k++) {
        if (cmm_pusharg(f, args[k]) < 0) return -1;
    }
    return cmm_push(f, CMM_CALLIND, ret, variadic ? 1 : 0, first, nargs + 1);
}

int32_t cmm_nkids(const CmmFun *f, int32_t n) {
    const CmmNode *x = &f->nodes.p[n];
    switch (x->op) {
        case CMM_CONST_INT:
        case CMM_CONST_FLT:
        case CMM_CONST_SYM:
        case CMM_VAR:
        case CMM_SLOT:
            return 0;
        case CMM_LOAD:
        case CMM_SEXT:
        case CMM_ZEXT:
        case CMM_NEGF:
        case CMM_ABSF:
        case CMM_FLTOFINT:
        case CMM_INTOFFLT:
        case CMM_FLTCONV:
        case CMM_TMPADDR:
            return 1;
        case CMM_CALL:
        case CMM_CALLIND:
            return x->b;
        default:
            return 2;
    }
}

int32_t cmm_kid(const CmmFun *f, int32_t n, int32_t k) {
    const CmmNode *x = &f->nodes.p[n];
    if (x->op == CMM_CALL || x->op == CMM_CALLIND) return f->args.p[x->a + k];
    return k == 0 ? x->a : x->b;
}

static void cmm_stmt(CmmFun *f, uint8_t kind, uint8_t chunk, int32_t a, int32_t b) {
    CmmStmt s;
    s.kind = kind;
    s.chunk = chunk;
    s.a = a;
    s.b = b;
    s.lo = f->stmt_lo;
    s.hi = (int32_t)f->nodes.n;
    f->stmts.push_back(*f->al, s);
    f->stmt_lo = s.hi;
}

void cmm_assign(CmmFun *f, int32_t var, int32_t e) {
    if (var < 0 || (size_t)var >= f->vars.n) {
        cmm_fail(f, "cmm: unknown variable");
        return;
    }
    if (!cmm_use(f, e)) return;
    if (cmm_ty(f, e) != f->vars.p[var].ty) {
        cmm_fail(f, "cmm: assignment type");
        return;
    }
    cmm_stmt(f, CMM_ASSIGN, 0, var, e);
}

void cmm_store(CmmFun *f, CmmChunk chunk, int32_t addr, int32_t e) {
    if (!cmm_use(f, addr) || !cmm_use(f, e)) return;
    if (cmm_ty(f, addr) != CMM_INT || cmm_ty(f, e) != cmm_chunk_type(chunk)) {
        cmm_fail(f, "cmm: store type");
        return;
    }
    cmm_stmt(f, CMM_STORE, chunk, addr, e);
}

void cmm_expr(CmmFun *f, int32_t e) {
    if (!cmm_use(f, e)) return;
    cmm_stmt(f, CMM_EXPR, 0, e, -1);
}

void cmm_if(CmmFun *f, int32_t cond) {
    if (!cmm_use(f, cond)) return;
    if (cmm_ty(f, cond) != CMM_INT) {
        cmm_fail(f, "cmm: condition type");
        return;
    }
    f->open.push_back(*f->al, CMM_OPEN_IF);
    cmm_stmt(f, CMM_IF, 0, cond, -1);
}

void cmm_else(CmmFun *f) {
    if (f->open.n == 0 || f->open.p[f->open.n - 1] != CMM_OPEN_IF) {
        cmm_fail(f, "cmm: else without if");
        return;
    }
    f->open.p[f->open.n - 1] = CMM_OPEN_ELSE;
    cmm_stmt(f, CMM_ELSE, 0, -1, -1);
}

void cmm_catch(CmmFun *f) {
    f->open.push_back(*f->al, CMM_OPEN_CATCH);
    cmm_stmt(f, CMM_CATCH, 0, -1, -1);
}

void cmm_handler(CmmFun *f, int32_t label) {
    if (f->open.n == 0 || f->open.p[f->open.n - 1] < CMM_OPEN_CATCH) {
        cmm_fail(f, "cmm: handler without catch");
        return;
    }
    if (label < 0 || label >= f->nlabels) {
        cmm_fail(f, "cmm: unknown label");
        return;
    }
    f->open.p[f->open.n - 1] = CMM_OPEN_HANDLER;
    cmm_stmt(f, CMM_HANDLER, 0, label, -1);
}

void cmm_end(CmmFun *f) {
    if (f->open.n == 0) {
        cmm_fail(f, "cmm: end without if or catch");
        return;
    }
    f->open.n--;
    cmm_stmt(f, CMM_END, 0, -1, -1);
}

void cmm_exit(CmmFun *f, int32_t label) {
    if (label < 0 || label >= f->nlabels) {
        cmm_fail(f, "cmm: unknown label");
        return;
    }
    cmm_stmt(f, CMM_EXIT, 0, label, -1);
}

void cmm_return(CmmFun *f, int32_t e) {
    if (f->ret == CMM_VOID) {
        if (e >= 0) cmm_fail(f, "cmm: value returned from a void function");
        cmm_stmt(f, CMM_RETURN, 0, -1, -1);
        return;
    }
    if (!cmm_use(f, e)) return;
    if (cmm_ty(f, e) != f->ret) {
        cmm_fail(f, "cmm: return type");
        return;
    }
    cmm_stmt(f, CMM_RETURN, 0, e, -1);
}

static void cmm_data(CmmProg *p, uint8_t kind, bool global, int64_t i, double x,
        const char *sym) {
    CmmData d;
    d.kind = kind;
    d.global = global;
    d.i = i;
    d.f = x;
    d.sym = sym;
    p->data.push_back(*p->al, d);
}

void cmm_dsymbol(CmmProg *p, const char *sym, bool global) {
    cmm_data(p, CMM_DSYMBOL, global, 0, 0.0, cmm_strdup(*p->al, sym, strlen(sym)));
}

void cmm_dint(CmmProg *p, CmmDataKind kind, int64_t i) {
    cmm_data(p, kind, false, i, 0.0, nullptr);
}

void cmm_dflt(CmmProg *p, CmmDataKind kind, double x) {
    cmm_data(p, kind, false, 0, x, nullptr);
}

void cmm_daddress(CmmProg *p, const char *sym) {
    cmm_data(p, CMM_DADDRESS, false, 0, 0.0, cmm_strdup(*p->al, sym, strlen(sym)));
}

void cmm_dstring(CmmProg *p, const char *bytes, int64_t len) {
    cmm_data(p, CMM_DSTRING, false, len, 0.0, cmm_strdup(*p->al, bytes, (size_t)len));
}

void cmm_dskip(CmmProg *p, int64_t n) {
    cmm_data(p, CMM_DSKIP, false, n, 0.0, nullptr);
}

void cmm_dalign(CmmProg *p, int64_t n) {
    cmm_data(p, CMM_DALIGN, false, n, 0.0, nullptr);
}

static const char *cmm_type_name(uint8_t ty) {
    switch (ty) {
        case CMM_INT: return "int";
        case CMM_F32: return "float32";
        case CMM_F64: return "float64";
        default: return "void";
    }
}

static const char *cmm_chunk_name(uint8_t chunk) {
    static const char *names[] = {
        "int8", "uint8", "int16", "uint16", "int32", "uint32", "int64",
        "float32", "float64"
    };
    return chunk <= CMM_DOUBLE ? names[chunk] : "?";
}

static const char *cmm_cmp_name(uint8_t cmp) {
    static const char *names[] = { "==", "!=", "<", "<=", ">", ">=" };
    return cmp <= CMM_GE ? names[cmp] : "?";
}

static const char *cmm_op_name(uint8_t op) {
    static const char *names[] = {
        "int", "float", "symbol", "var", "slot", "load",
        "addi", "subi", "muli", "divi", "modi",
        "and", "or", "xor", "lsl", "lsr", "asr",
        "cmpi", "cmpu", "sext", "zext",
        "negf", "absf", "addf", "subf", "mulf", "divf", "cmpf",
        "floatofint", "intoffloat", "floatconv", "tmpaddr",
        "call", "callind"
    };
    return op <= CMM_CALLIND ? names[op] : "?";
}

static void cmm_print_head(const CmmFun *f, int32_t n, std::string &out) {
    const CmmNode *x = &f->nodes.p[n];
    char buf[64];
    switch (x->op) {
        case CMM_CONST_INT:
            snprintf(buf, sizeof(buf), "%lld", (long long)x->i);
            out += buf;
            break;
        case CMM_CONST_FLT:
            snprintf(buf, sizeof(buf), "%.17g", x->f);
            out += buf;
            if (x->ty == CMM_F32) out += "f";
            break;
        case CMM_CONST_SYM:
            out += "\"";
            out += x->sym;
            out += "\"";
            break;
        case CMM_VAR:
            out += f->vars.p[x->a].name;
            break;
        case CMM_SLOT:
            snprintf(buf, sizeof(buf), "slot%d", x->a);
            out += buf;
            break;
        case CMM_LOAD:
            out += "(load ";
            out += cmm_chunk_name(x->aux);
            break;
        case CMM_CMPI:
        case CMM_CMPU:
        case CMM_CMPF:
            out += "(";
            out += cmm_op_name(x->op);
            out += " ";
            out += cmm_cmp_name(x->aux);
            break;
        case CMM_SEXT:
        case CMM_ZEXT:
            snprintf(buf, sizeof(buf), "(%s %d", cmm_op_name(x->op), x->aux);
            out += buf;
            break;
        case CMM_FLTOFINT:
        case CMM_INTOFFLT:
        case CMM_FLTCONV:
            out += "(";
            out += cmm_op_name(x->op);
            out += " ";
            out += cmm_type_name(x->ty);
            break;
        case CMM_TMPADDR:
            snprintf(buf, sizeof(buf), "(tmpaddr slot%d %s", x->b,
                cmm_chunk_name(x->aux));
            out += buf;
            break;
        case CMM_CALL:
            out += "(call \"";
            out += x->sym;
            out += "\"";
            break;
        default:
            out += "(";
            out += cmm_op_name(x->op);
            break;
    }
}

static void cmm_print_tail(const CmmFun *f, int32_t n, std::string &out) {
    const CmmNode *x = &f->nodes.p[n];
    if (x->op <= CMM_SLOT) return;
    if (x->op == CMM_CALL || x->op == CMM_CALLIND) {
        out += " : ";
        out += cmm_type_name(x->ty);
        if (x->aux) out += " variadic";
    }
    out += ")";
}

static void cmm_print_expr(const CmmFun *f, const CmmStmt *s, int32_t root,
        Vec<int32_t> &stack, std::string &out) {
    stack.n = 0;
    stack.push_back(*f->al, root);
    stack.push_back(*f->al, 0);
    cmm_print_head(f, root, out);
    int64_t guard = 2 * ((int64_t)s->hi - s->lo) + 2;
    while (stack.n > 0 && guard-- > 0) {
        int32_t n = stack.p[stack.n - 2];
        int32_t k = stack.p[stack.n - 1];
        if (k >= cmm_nkids(f, n)) {
            cmm_print_tail(f, n, out);
            stack.n -= 2;
            continue;
        }
        stack.p[stack.n - 1] = k + 1;
        int32_t kid = cmm_kid(f, n, k);
        out += " ";
        cmm_print_head(f, kid, out);
        stack.push_back(*f->al, kid);
        stack.push_back(*f->al, 0);
    }
}

static void cmm_indent(int32_t depth, std::string &out) {
    for (int32_t k = 0; k < depth; k++) out += "  ";
}

static void cmm_print_fun(const CmmFun *f, std::string &out) {
    Vec<int32_t> stack;
    stack.reserve(*f->al, 32);
    out += "(function \"";
    out += f->name;
    out += "\" (";
    for (int32_t v = 0; v < f->nparams; v++) {
        if (v > 0) out += " ";
        out += f->vars.p[v].name;
        out += ": ";
        out += cmm_type_name(f->vars.p[v].ty);
    }
    out += ") : ";
    out += cmm_type_name(f->ret);
    out += "\n";
    int32_t depth = 1;
    char buf[32];
    for (size_t k = 0; k < f->stmts.n; k++) {
        const CmmStmt *s = &f->stmts.p[k];
        switch (s->kind) {
            case CMM_ASSIGN:
                cmm_indent(depth, out);
                out += "(assign ";
                out += f->vars.p[s->a].name;
                out += " ";
                cmm_print_expr(f, s, s->b, stack, out);
                out += ")\n";
                break;
            case CMM_STORE:
                cmm_indent(depth, out);
                out += "(store ";
                out += cmm_chunk_name(s->chunk);
                out += " ";
                cmm_print_expr(f, s, s->a, stack, out);
                out += " ";
                cmm_print_expr(f, s, s->b, stack, out);
                out += ")\n";
                break;
            case CMM_EXPR:
                cmm_indent(depth, out);
                cmm_print_expr(f, s, s->a, stack, out);
                out += "\n";
                break;
            case CMM_IF:
                cmm_indent(depth, out);
                out += "(if ";
                cmm_print_expr(f, s, s->a, stack, out);
                out += "\n";
                depth++;
                break;
            case CMM_ELSE:
                cmm_indent(depth - 1, out);
                out += "else\n";
                break;
            case CMM_CATCH:
                cmm_indent(depth, out);
                out += "(catch\n";
                depth++;
                break;
            case CMM_HANDLER:
                cmm_indent(depth - 1, out);
                snprintf(buf, sizeof(buf), "with %d:\n", s->a);
                out += buf;
                break;
            case CMM_END:
                if (depth > 1) depth--;
                cmm_indent(depth, out);
                out += ")\n";
                break;
            case CMM_EXIT:
                cmm_indent(depth, out);
                snprintf(buf, sizeof(buf), "(exit %d)\n", s->a);
                out += buf;
                break;
            case CMM_RETURN:
                cmm_indent(depth, out);
                out += "(return";
                if (s->a >= 0) {
                    out += " ";
                    cmm_print_expr(f, s, s->a, stack, out);
                }
                out += ")\n";
                break;
            default:
                break;
        }
    }
    out += ")\n";
}

static void cmm_print_data(const CmmProg *p, std::string &out) {
    static const char *names[] = {
        "", "int8", "int16", "int32", "int64", "float32", "float64",
        "address", "string", "skip", "align"
    };
    char buf[64];
    out += "(data\n";
    for (size_t k = 0; k < p->data.n; k++) {
        const CmmData *d = &p->data.p[k];
        switch (d->kind) {
            case CMM_DSYMBOL:
                out += d->global ? "  global \"" : "  \"";
                out += d->sym;
                out += "\":\n";
                break;
            case CMM_DSINGLE:
            case CMM_DDOUBLE:
                snprintf(buf, sizeof(buf), "  %s %.17g\n", names[d->kind], d->f);
                out += buf;
                break;
            case CMM_DADDRESS:
                out += "  address \"";
                out += d->sym;
                out += "\"\n";
                break;
            case CMM_DSTRING:
                snprintf(buf, sizeof(buf), "  string %lld bytes\n", (long long)d->i);
                out += buf;
                break;
            default:
                snprintf(buf, sizeof(buf), "  %s %lld\n", names[d->kind],
                    (long long)d->i);
                out += buf;
                break;
        }
    }
    out += ")\n";
}

void cmm_print(const CmmProg *p, std::string &out) {
    if (p->data.n > 0) cmm_print_data(p, out);
    for (size_t k = 0; k < p->funs.n; k++) {
        cmm_print_fun(p->funs.p[k], out);
    }
}

}
