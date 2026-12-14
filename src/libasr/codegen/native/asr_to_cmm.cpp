#include <cstring>
#include <map>
#include <string>

#include <libasr/asr_utils.h>
#include <libasr/pass/intrinsic_function_registry.h>
#include <libasr/codegen/native/asr_to_cmm.h>

namespace LCompilers {

enum {
    A2C_SLOT,
    A2C_REF,
    A2C_GLOBAL
};

enum {
    A2C_MAXDEPTH = 4000
};

struct A2CVar {
    uint8_t kind;
    int32_t id;
    const char *sym;
};

struct A2CType {
    uint8_t ty;
    uint8_t chunk;
    int32_t size;
};

struct A2CLoop {
    const char *name;
    int32_t next;
    int32_t done;
};

struct A2C {
    Allocator *al;
    CmmProg *prog;
    CmmFun *f;
    diag::Diagnostics *diag;
    bool failed;
    int32_t depth;
    int32_t nstrings;
    const ASR::Variable_t *retvar;
    std::map<const ASR::Variable_t*, A2CVar> locals;
    std::map<const ASR::Variable_t*, A2CVar> globals;
    std::map<std::string, const char*> strings;
    Vec<A2CLoop> loops;
    Vec<ASR::Function_t*> funs;
};

static void a2c_stmts(A2C *A, ASR::stmt_t **body, size_t n);
static int32_t a2c_expr(A2C *A, ASR::expr_t *e);

static int32_t a2c_fail(A2C *A, const Location &loc, const std::string &what) {
    if (!A->failed) {
        A->diag->add(diag::Diagnostic(
            "native backend: " + what + " is not supported yet",
            diag::Level::Error, diag::Stage::CodeGen,
            {diag::Label("", {loc})}));
    }
    A->failed = true;
    return -1;
}

static const char *a2c_str(A2C *A, const std::string &s) {
    char *p = A->al->allocate<char>(s.size() + 1);
    memcpy(p, s.c_str(), s.size() + 1);
    return p;
}

static bool a2c_plain(const ASR::Variable_t *v) {
    return v->m_common_block == nullptr && v->n_codims == 0
        && !v->m_is_volatile && !v->m_target_attr;
}

static bool a2c_type(ASR::ttype_t *t, A2CType *T) {
    int kind = 0;
    switch (t->type) {
        case ASR::ttypeType::Integer:
            kind = ASR::down_cast<ASR::Integer_t>(t)->m_kind;
            break;
        case ASR::ttypeType::Logical:
            kind = ASR::down_cast<ASR::Logical_t>(t)->m_kind;
            break;
        case ASR::ttypeType::Real:
            kind = ASR::down_cast<ASR::Real_t>(t)->m_kind;
            if (kind != 4 && kind != 8) return false;
            T->ty = kind == 4 ? CMM_F32 : CMM_F64;
            T->chunk = kind == 4 ? CMM_SINGLE : CMM_DOUBLE;
            T->size = kind;
            return true;
        default:
            return false;
    }
    T->ty = CMM_INT;
    T->size = kind;
    switch (kind) {
        case 1: T->chunk = CMM_S8; break;
        case 2: T->chunk = CMM_S16; break;
        case 4: T->chunk = CMM_S32; break;
        case 8: T->chunk = CMM_W64; break;
        default: return false;
    }
    return true;
}

static int32_t a2c_wrap(A2C *A, int32_t e, int32_t size) {
    if (e < 0 || size >= 8) return e;
    return cmm_ext(A->f, CMM_SEXT, 8 * size, e);
}

static const char *a2c_literal(A2C *A, const std::string &s) {
    auto it = A->strings.find(s);
    if (it != A->strings.end()) return it->second;
    std::string sym = ".LS" + std::to_string(A->nstrings++);
    cmm_dsymbol(A->prog, sym.c_str(), false);
    cmm_dstring(A->prog, s.c_str(), (int64_t)s.size() + 1);
    const char *p = a2c_str(A, sym);
    A->strings[s] = p;
    return p;
}

static std::string a2c_scope_prefix(const ASR::symbol_t *sym) {
    std::string prefix;
    const ASR::symbol_t *owner = ASRUtils::get_asr_owner(sym);
    int32_t guard = 64;
    while (owner != nullptr && guard-- > 0) {
        if (ASR::is_a<ASR::Module_t>(*owner)) {
            return "__module_" + std::string(ASRUtils::symbol_name(owner))
                + "_" + prefix;
        }
        prefix = std::string(ASRUtils::symbol_name(owner)) + "." + prefix;
        owner = ASRUtils::get_asr_owner(owner);
    }
    return prefix;
}

static const char *a2c_fname(A2C *A, const ASR::Function_t *fn) {
    ASR::FunctionType_t *ft = ASRUtils::get_FunctionType(fn);
    if (ft->m_abi == ASR::abiType::BindC) {
        return ft->m_bindc_name != nullptr ? ft->m_bindc_name : fn->m_name;
    }
    const ASR::symbol_t *sym = (const ASR::symbol_t*)fn;
    const ASR::symbol_t *owner = ASRUtils::get_asr_owner(sym);
    bool in_module = owner != nullptr && ASR::is_a<ASR::Module_t>(*owner);
    if (ft->m_deftype != ASR::deftypeType::Implementation && !in_module) {
        return fn->m_name;
    }
    return a2c_str(A, a2c_scope_prefix(sym) + fn->m_name);
}

static bool a2c_fglobal(const ASR::Function_t *fn) {
    const ASR::symbol_t *owner = ASRUtils::get_asr_owner(
        (const ASR::symbol_t*)fn);
    return owner == nullptr || ASR::is_a<ASR::Module_t>(*owner);
}

static const A2CVar *a2c_lookup(A2C *A, const ASR::Variable_t *v) {
    auto it = A->locals.find(v);
    if (it != A->locals.end()) return &it->second;
    it = A->globals.find(v);
    if (it != A->globals.end()) return &it->second;
    return nullptr;
}

static const ASR::Variable_t *a2c_variable(ASR::expr_t *e) {
    if (!ASR::is_a<ASR::Var_t>(*e)) return nullptr;
    ASR::symbol_t *s = ASRUtils::symbol_get_past_external(
        ASR::down_cast<ASR::Var_t>(e)->m_v);
    if (s == nullptr || !ASR::is_a<ASR::Variable_t>(*s)) return nullptr;
    return ASR::down_cast<ASR::Variable_t>(s);
}

static int32_t a2c_addr(A2C *A, const A2CVar *v) {
    switch (v->kind) {
        case A2C_SLOT: return cmm_slot(A->f, v->id);
        case A2C_REF: return cmm_var(A->f, v->id);
        default: return cmm_sym(A->f, v->sym);
    }
}

static int32_t a2c_const(A2C *A, ASR::expr_t *e) {
    A2CType T;
    switch (e->type) {
        case ASR::exprType::IntegerConstant:
            return cmm_int(A->f, ASR::down_cast<ASR::IntegerConstant_t>(e)->m_n);
        case ASR::exprType::LogicalConstant:
            return cmm_int(A->f,
                ASR::down_cast<ASR::LogicalConstant_t>(e)->m_value ? 1 : 0);
        case ASR::exprType::RealConstant: {
            ASR::RealConstant_t *x = ASR::down_cast<ASR::RealConstant_t>(e);
            if (!a2c_type(x->m_type, &T)) {
                return a2c_fail(A, e->base.loc, "this real kind");
            }
            return cmm_flt(A->f, (CmmType)T.ty, x->m_r);
        }
        default:
            return -1;
    }
}

static bool a2c_isconst(ASR::expr_t *e) {
    return e != nullptr && (ASR::is_a<ASR::IntegerConstant_t>(*e)
        || ASR::is_a<ASR::LogicalConstant_t>(*e)
        || ASR::is_a<ASR::RealConstant_t>(*e));
}

static int32_t a2c_var(A2C *A, ASR::expr_t *e) {
    A2CType T;
    const ASR::Variable_t *v = a2c_variable(e);
    if (v == nullptr) return a2c_fail(A, e->base.loc, "this kind of name");
    if (v->m_storage == ASR::storage_typeType::Parameter
            && a2c_isconst(v->m_value)) {
        return a2c_const(A, v->m_value);
    }
    const A2CVar *s = a2c_lookup(A, v);
    if (s == nullptr || !a2c_type(v->m_type, &T)) {
        return a2c_fail(A, e->base.loc,
            "the type of `" + std::string(v->m_name) + "`");
    }
    return cmm_load(A->f, (CmmChunk)T.chunk, a2c_addr(A, s));
}

static CmmCmp a2c_cmpop(ASR::cmpopType op) {
    switch (op) {
        case ASR::cmpopType::Eq: return CMM_EQ;
        case ASR::cmpopType::NotEq: return CMM_NE;
        case ASR::cmpopType::Lt: return CMM_LT;
        case ASR::cmpopType::LtE: return CMM_LE;
        case ASR::cmpopType::Gt: return CMM_GT;
        default: return CMM_GE;
    }
}

static int32_t a2c_intbinop(A2C *A, ASR::IntegerBinOp_t *x) {
    A2CType T;
    if (!a2c_type(x->m_type, &T)) {
        return a2c_fail(A, x->base.base.loc, "this integer kind");
    }
    CmmOp op = CMM_ADDI;
    bool wrap = true;
    switch (x->m_op) {
        case ASR::binopType::Add: op = CMM_ADDI; break;
        case ASR::binopType::Sub: op = CMM_SUBI; break;
        case ASR::binopType::Mul: op = CMM_MULI; break;
        case ASR::binopType::Div: op = CMM_DIVI; break;
        case ASR::binopType::BitAnd: op = CMM_AND; wrap = false; break;
        case ASR::binopType::BitOr: op = CMM_OR; wrap = false; break;
        case ASR::binopType::BitXor: op = CMM_XOR; wrap = false; break;
        case ASR::binopType::BitLShift: op = CMM_LSL; break;
        case ASR::binopType::BitRShift: op = CMM_ASR; wrap = false; break;
        default:
            return a2c_fail(A, x->base.base.loc, "this integer operator");
    }
    int32_t a = a2c_expr(A, x->m_left);
    int32_t b = a2c_expr(A, x->m_right);
    if (a < 0 || b < 0) return -1;
    int32_t r = cmm_op2(A->f, op, a, b);
    return wrap ? a2c_wrap(A, r, T.size) : r;
}

static int32_t a2c_realbinop(A2C *A, ASR::RealBinOp_t *x) {
    A2CType T;
    if (!a2c_type(x->m_type, &T)) {
        return a2c_fail(A, x->base.base.loc, "this real kind");
    }
    int32_t a = a2c_expr(A, x->m_left);
    int32_t b = a2c_expr(A, x->m_right);
    if (a < 0 || b < 0) return -1;
    int32_t args[2] = { a, b };
    switch (x->m_op) {
        case ASR::binopType::Add: return cmm_op2(A->f, CMM_ADDF, a, b);
        case ASR::binopType::Sub: return cmm_op2(A->f, CMM_SUBF, a, b);
        case ASR::binopType::Mul: return cmm_op2(A->f, CMM_MULF, a, b);
        case ASR::binopType::Div: return cmm_op2(A->f, CMM_DIVF, a, b);
        case ASR::binopType::Pow:
            return cmm_call(A->f, T.ty == CMM_F32 ? "powf" : "pow",
                (CmmType)T.ty, args, 2, false);
        default:
            return a2c_fail(A, x->base.base.loc, "this real operator");
    }
}

static int32_t a2c_logicalbinop(A2C *A, ASR::LogicalBinOp_t *x) {
    int32_t a = a2c_expr(A, x->m_left);
    int32_t b = a2c_expr(A, x->m_right);
    if (a < 0 || b < 0) return -1;
    switch (x->m_op) {
        case ASR::logicalbinopType::And: return cmm_op2(A->f, CMM_AND, a, b);
        case ASR::logicalbinopType::Or: return cmm_op2(A->f, CMM_OR, a, b);
        case ASR::logicalbinopType::Eqv:
            return cmm_op2(A->f, CMM_XOR, cmm_op2(A->f, CMM_XOR, a, b),
                cmm_int(A->f, 1));
        default:
            return cmm_op2(A->f, CMM_XOR, a, b);
    }
}

static int32_t a2c_cast(A2C *A, ASR::Cast_t *x) {
    A2CType T;
    A2CType S;
    if (!a2c_type(x->m_type, &T)
            || !a2c_type(ASRUtils::expr_type(x->m_arg), &S)) {
        return a2c_fail(A, x->base.base.loc, "this conversion");
    }
    int32_t a = a2c_expr(A, x->m_arg);
    if (a < 0) return -1;
    switch (x->m_kind) {
        case ASR::cast_kindType::IntegerToReal:
        case ASR::cast_kindType::LogicalToReal:
            return cmm_conv(A->f, CMM_FLTOFINT, (CmmType)T.ty, a);
        case ASR::cast_kindType::RealToInteger:
            return a2c_wrap(A, cmm_conv(A->f, CMM_INTOFFLT, CMM_INT, a), T.size);
        case ASR::cast_kindType::RealToReal:
            if (T.ty == S.ty) return a;
            return cmm_conv(A->f, CMM_FLTCONV, (CmmType)T.ty, a);
        case ASR::cast_kindType::IntegerToInteger:
            return T.size < S.size ? a2c_wrap(A, a, T.size) : a;
        case ASR::cast_kindType::LogicalToInteger:
        case ASR::cast_kindType::LogicalToLogical:
            return a;
        case ASR::cast_kindType::IntegerToLogical:
            return cmm_cmp(A->f, CMM_CMPI, CMM_NE, a, cmm_int(A->f, 0));
        case ASR::cast_kindType::RealToLogical:
            return cmm_cmp(A->f, CMM_CMPF, CMM_NE, a,
                cmm_flt(A->f, (CmmType)S.ty, 0.0));
        default:
            return a2c_fail(A, x->base.base.loc, "this conversion");
    }
}

static int32_t a2c_byref(A2C *A, ASR::expr_t *actual) {
    A2CType T;
    const ASR::Variable_t *v = a2c_variable(actual);
    if (v != nullptr && v->m_storage != ASR::storage_typeType::Parameter) {
        const A2CVar *s = a2c_lookup(A, v);
        if (s == nullptr) {
            return a2c_fail(A, actual->base.loc,
                "the type of `" + std::string(v->m_name) + "`");
        }
        return a2c_addr(A, s);
    }
    if (!a2c_type(ASRUtils::expr_type(actual), &T)) {
        return a2c_fail(A, actual->base.loc, "an argument of this type");
    }
    int32_t e = a2c_expr(A, actual);
    if (e < 0) return -1;
    int32_t slot = cmm_newslot(A->f, T.size, T.size);
    return cmm_tmpaddr(A->f, (CmmChunk)T.chunk, slot, e);
}

static int32_t a2c_call(A2C *A, ASR::symbol_t *name, ASR::call_arg_t *args,
        size_t nargs, const Location &loc) {
    ASR::symbol_t *s = ASRUtils::symbol_get_past_external(name);
    if (s == nullptr || !ASR::is_a<ASR::Function_t>(*s)) {
        return a2c_fail(A, loc, "a call through a procedure variable");
    }
    ASR::Function_t *fn = ASR::down_cast<ASR::Function_t>(s);
    if (nargs != fn->n_args) {
        return a2c_fail(A, loc, "a call with this argument list");
    }
    A2CType R;
    CmmType ret = CMM_VOID;
    R.size = 8;
    if (fn->m_return_var != nullptr) {
        if (!a2c_type(ASRUtils::expr_type(fn->m_return_var), &R)) {
            return a2c_fail(A, loc, "a function result of this type");
        }
        ret = (CmmType)R.ty;
    }
    Vec<int32_t> argv;
    argv.reserve(*A->al, nargs);
    for (size_t k = 0; k < nargs; k++) {
        const ASR::Variable_t *formal = a2c_variable(fn->m_args[k]);
        ASR::expr_t *actual = args[k].m_value;
        if (formal == nullptr) {
            return a2c_fail(A, loc, "a procedure passed as an argument");
        }
        int32_t e = -1;
        if (actual == nullptr) {
            if (formal->m_value_attr) {
                return a2c_fail(A, loc, "an absent argument passed by value");
            }
            e = cmm_int(A->f, 0);
        } else if (formal->m_value_attr) {
            e = a2c_expr(A, actual);
        } else {
            e = a2c_byref(A, actual);
        }
        if (e < 0) return -1;
        argv.push_back(*A->al, e);
    }
    int32_t r = cmm_call(A->f, a2c_fname(A, fn), ret, argv.p, (int32_t)nargs,
        false);
    return ret == CMM_INT ? a2c_wrap(A, r, R.size) : r;
}

static int32_t a2c_intrinsic(A2C *A, ASR::IntrinsicElementalFunction_t *x) {
    A2CType T;
    typedef ASRUtils::IntrinsicElementalFunctions Id;
    if (x->m_type == nullptr || !a2c_type(x->m_type, &T)) {
        return a2c_fail(A, x->base.base.loc, "this intrinsic");
    }
    if (x->m_intrinsic_id == (int64_t)Id::Abs && x->n_args == 1
            && T.ty != CMM_INT) {
        int32_t a = a2c_expr(A, x->m_args[0]);
        return a < 0 ? -1 : cmm_op1(A->f, CMM_ABSF, a);
    }
    if (x->m_intrinsic_id == (int64_t)Id::Sqrt && x->n_args == 1
            && T.ty != CMM_INT) {
        int32_t a = a2c_expr(A, x->m_args[0]);
        if (a < 0) return -1;
        return cmm_call(A->f, T.ty == CMM_F32 ? "sqrtf" : "sqrt", (CmmType)T.ty,
            &a, 1, false);
    }
    return a2c_fail(A, x->base.base.loc, "this intrinsic");
}

static int32_t a2c_expr(A2C *A, ASR::expr_t *e) {
    if (A->failed) return -1;
    if (A->depth >= A2C_MAXDEPTH) {
        return a2c_fail(A, e->base.loc, "an expression nested this deeply");
    }
    ASR::expr_t *value = ASRUtils::expr_value(e);
    if (a2c_isconst(value)) return a2c_const(A, value);
    A->depth++;
    int32_t r = -1;
    int32_t a = -1;
    int32_t b = -1;
    switch (e->type) {
        case ASR::exprType::IntegerConstant:
        case ASR::exprType::LogicalConstant:
        case ASR::exprType::RealConstant:
            r = a2c_const(A, e);
            break;
        case ASR::exprType::Var:
            r = a2c_var(A, e);
            break;
        case ASR::exprType::IntegerBinOp:
            r = a2c_intbinop(A, ASR::down_cast<ASR::IntegerBinOp_t>(e));
            break;
        case ASR::exprType::IntegerUnaryMinus: {
            ASR::IntegerUnaryMinus_t *x
                = ASR::down_cast<ASR::IntegerUnaryMinus_t>(e);
            A2CType T;
            if (!a2c_type(x->m_type, &T)) {
                r = a2c_fail(A, e->base.loc, "this integer kind");
                break;
            }
            a = a2c_expr(A, x->m_arg);
            if (a >= 0) {
                r = a2c_wrap(A, cmm_op2(A->f, CMM_SUBI, cmm_int(A->f, 0), a),
                    T.size);
            }
            break;
        }
        case ASR::exprType::IntegerBitNot:
            a = a2c_expr(A, ASR::down_cast<ASR::IntegerBitNot_t>(e)->m_arg);
            if (a >= 0) r = cmm_op2(A->f, CMM_XOR, a, cmm_int(A->f, -1));
            break;
        case ASR::exprType::IntegerCompare: {
            ASR::IntegerCompare_t *x = ASR::down_cast<ASR::IntegerCompare_t>(e);
            a = a2c_expr(A, x->m_left);
            b = a2c_expr(A, x->m_right);
            if (a >= 0 && b >= 0) {
                r = cmm_cmp(A->f, CMM_CMPI, a2c_cmpop(x->m_op), a, b);
            }
            break;
        }
        case ASR::exprType::LogicalCompare: {
            ASR::LogicalCompare_t *x = ASR::down_cast<ASR::LogicalCompare_t>(e);
            a = a2c_expr(A, x->m_left);
            b = a2c_expr(A, x->m_right);
            if (a >= 0 && b >= 0) {
                r = cmm_cmp(A->f, CMM_CMPI, a2c_cmpop(x->m_op), a, b);
            }
            break;
        }
        case ASR::exprType::RealCompare: {
            ASR::RealCompare_t *x = ASR::down_cast<ASR::RealCompare_t>(e);
            a = a2c_expr(A, x->m_left);
            b = a2c_expr(A, x->m_right);
            if (a >= 0 && b >= 0) {
                r = cmm_cmp(A->f, CMM_CMPF, a2c_cmpop(x->m_op), a, b);
            }
            break;
        }
        case ASR::exprType::RealBinOp:
            r = a2c_realbinop(A, ASR::down_cast<ASR::RealBinOp_t>(e));
            break;
        case ASR::exprType::RealUnaryMinus:
            a = a2c_expr(A, ASR::down_cast<ASR::RealUnaryMinus_t>(e)->m_arg);
            if (a >= 0) r = cmm_op1(A->f, CMM_NEGF, a);
            break;
        case ASR::exprType::LogicalNot:
            a = a2c_expr(A, ASR::down_cast<ASR::LogicalNot_t>(e)->m_arg);
            if (a >= 0) r = cmm_op2(A->f, CMM_XOR, a, cmm_int(A->f, 1));
            break;
        case ASR::exprType::LogicalBinOp:
            r = a2c_logicalbinop(A, ASR::down_cast<ASR::LogicalBinOp_t>(e));
            break;
        case ASR::exprType::Cast:
            r = a2c_cast(A, ASR::down_cast<ASR::Cast_t>(e));
            break;
        case ASR::exprType::FunctionCall: {
            ASR::FunctionCall_t *x = ASR::down_cast<ASR::FunctionCall_t>(e);
            if (x->m_dt != nullptr) {
                r = a2c_fail(A, e->base.loc, "a type-bound call");
                break;
            }
            r = a2c_call(A, x->m_name, x->m_args, x->n_args, e->base.loc);
            break;
        }
        case ASR::exprType::IntrinsicElementalFunction:
            r = a2c_intrinsic(A,
                ASR::down_cast<ASR::IntrinsicElementalFunction_t>(e));
            break;
        default:
            r = a2c_fail(A, e->base.loc, "this expression (ASR expr "
                + std::to_string((int)e->type) + ")");
            break;
    }
    A->depth--;
    if (r < 0 && !A->failed) {
        a2c_fail(A, e->base.loc, "this expression");
    }
    return r;
}

static void a2c_assign(A2C *A, ASR::Assignment_t *x) {
    A2CType T;
    if (x->m_overloaded != nullptr) {
        a2c_stmts(A, &x->m_overloaded, 1);
        return;
    }
    const ASR::Variable_t *v = a2c_variable(x->m_target);
    const A2CVar *s = v != nullptr ? a2c_lookup(A, v) : nullptr;
    if (s == nullptr || !a2c_type(v->m_type, &T)) {
        a2c_fail(A, x->base.base.loc, "an assignment to this kind of target");
        return;
    }
    int32_t addr = a2c_addr(A, s);
    int32_t e = a2c_expr(A, x->m_value);
    if (e < 0) return;
    cmm_store(A->f, (CmmChunk)T.chunk, addr, e);
}

static void a2c_while(A2C *A, ASR::WhileLoop_t *x) {
    if (x->n_orelse != 0) {
        a2c_fail(A, x->base.base.loc, "a loop with an else part");
        return;
    }
    A2CLoop L;
    L.name = x->m_name;
    L.next = cmm_label(A->f);
    L.done = cmm_label(A->f);
    cmm_catch(A->f);
    cmm_exit(A->f, L.next);
    cmm_handler(A->f, L.next);
    int32_t test = a2c_expr(A, x->m_test);
    if (test < 0) return;
    cmm_if(A->f, test);
    cmm_else(A->f);
    cmm_exit(A->f, L.done);
    cmm_end(A->f);
    A->loops.push_back(*A->al, L);
    a2c_stmts(A, x->m_body, x->n_body);
    A->loops.n--;
    cmm_exit(A->f, L.next);
    cmm_handler(A->f, L.done);
    cmm_end(A->f);
}

static int32_t a2c_doloop_done(A2C *A, int32_t i, int32_t last, int32_t step,
        ASR::expr_t *inc) {
    CmmFun *f = A->f;
    ASR::expr_t *value = inc != nullptr ? ASRUtils::expr_value(inc) : nullptr;
    if (inc == nullptr || (value != nullptr
            && ASR::is_a<ASR::IntegerConstant_t>(*value))) {
        int64_t n = inc == nullptr ? 1
            : ASR::down_cast<ASR::IntegerConstant_t>(value)->m_n;
        return cmm_cmp(f, CMM_CMPI, n >= 0 ? CMM_GT : CMM_LT, i,
            cmm_var(f, last));
    }
    int32_t up = cmm_op2(f, CMM_AND,
        cmm_cmp(f, CMM_CMPI, CMM_GT, cmm_var(f, step), cmm_int(f, 0)),
        cmm_cmp(f, CMM_CMPI, CMM_GT, i, cmm_var(f, last)));
    return up;
}

static void a2c_doloop(A2C *A, ASR::DoLoop_t *x) {
    A2CType T;
    CmmFun *f = A->f;
    ASR::do_loop_head_t *h = &x->m_head;
    const ASR::Variable_t *v = h->m_v != nullptr ? a2c_variable(h->m_v) : nullptr;
    const A2CVar *s = v != nullptr ? a2c_lookup(A, v) : nullptr;
    if (s == nullptr || h->m_start == nullptr || h->m_end == nullptr
            || !a2c_type(v->m_type, &T) || T.ty != CMM_INT
            || x->n_orelse != 0) {
        a2c_fail(A, x->base.base.loc, "this form of do loop");
        return;
    }
    int32_t last = cmm_local(f, CMM_INT, "do_last");
    int32_t step = cmm_local(f, CMM_INT, "do_step");
    int32_t e = a2c_expr(A, h->m_start);
    if (e < 0) return;
    cmm_store(f, (CmmChunk)T.chunk, a2c_addr(A, s), e);
    e = a2c_expr(A, h->m_end);
    if (e < 0) return;
    cmm_assign(f, last, e);
    e = h->m_increment != nullptr ? a2c_expr(A, h->m_increment) : cmm_int(f, 1);
    if (e < 0) return;
    cmm_assign(f, step, e);

    A2CLoop L;
    int32_t head = cmm_label(f);
    L.name = x->m_name;
    L.next = cmm_label(f);
    L.done = cmm_label(f);
    cmm_catch(f);
    cmm_exit(f, head);
    cmm_handler(f, head);
    int32_t i = cmm_load(f, (CmmChunk)T.chunk, a2c_addr(A, s));
    ASR::expr_t *inc = h->m_increment;
    ASR::expr_t *incv = inc != nullptr ? ASRUtils::expr_value(inc) : nullptr;
    bool fixed = inc == nullptr
        || (incv != nullptr && ASR::is_a<ASR::IntegerConstant_t>(*incv));
    cmm_if(f, a2c_doloop_done(A, i, last, step, inc));
    cmm_exit(f, L.done);
    cmm_end(f);
    if (!fixed) {
        cmm_if(f, cmm_op2(f, CMM_AND,
            cmm_cmp(f, CMM_CMPI, CMM_LT, cmm_var(f, step), cmm_int(f, 0)),
            cmm_cmp(f, CMM_CMPI, CMM_LT,
                cmm_load(f, (CmmChunk)T.chunk, a2c_addr(A, s)),
                cmm_var(f, last))));
        cmm_exit(f, L.done);
        cmm_end(f);
    }
    cmm_catch(f);
    A->loops.push_back(*A->al, L);
    a2c_stmts(A, x->m_body, x->n_body);
    A->loops.n--;
    cmm_handler(f, L.next);
    cmm_end(f);
    int32_t addr = a2c_addr(A, s);
    int32_t next = cmm_op2(f, CMM_ADDI,
        cmm_load(f, (CmmChunk)T.chunk, a2c_addr(A, s)), cmm_var(f, step));
    cmm_store(f, (CmmChunk)T.chunk, addr, a2c_wrap(A, next, T.size));
    cmm_exit(f, head);
    cmm_handler(f, L.done);
    cmm_end(f);
}

static void a2c_loopjump(A2C *A, const char *name, bool cycle,
        const Location &loc) {
    for (size_t k = A->loops.n; k > 0; k--) {
        const A2CLoop *L = &A->loops.p[k - 1];
        bool match = name == nullptr
            || (L->name != nullptr && strcmp(L->name, name) == 0);
        if (!match) continue;
        cmm_exit(A->f, cycle ? L->next : L->done);
        return;
    }
    a2c_fail(A, loc, cycle ? "a cycle outside a loop" : "an exit from a block");
}

static void a2c_return(A2C *A) {
    A2CType T;
    if (A->retvar == nullptr) {
        cmm_return(A->f, -1);
        return;
    }
    const A2CVar *s = a2c_lookup(A, A->retvar);
    a2c_type(A->retvar->m_type, &T);
    cmm_return(A->f, cmm_load(A->f, (CmmChunk)T.chunk, a2c_addr(A, s)));
}

static void a2c_stop(A2C *A, ASR::expr_t *code, bool error, const Location &loc) {
    CmmFun *f = A->f;
    int32_t args[4];
    int32_t n = 0;
    int32_t status = -1;
    if (code != nullptr) {
        A2CType T;
        if (!a2c_type(ASRUtils::expr_type(code), &T) || T.ty != CMM_INT) {
            a2c_fail(A, loc, "a stop code of this type");
            return;
        }
        int32_t e = a2c_expr(A, code);
        if (e < 0) return;
        status = cmm_local(f, CMM_INT, "stop_code");
        cmm_assign(f, status, e);
    }
    if (code != nullptr || error) {
        args[n++] = cmm_sym(f, a2c_literal(A, code != nullptr ? "%s %d%s"
            : "%s%s"));
        args[n++] = cmm_sym(f, a2c_literal(A, error ? "ERROR STOP" : "STOP"));
        if (code != nullptr) args[n++] = cmm_var(f, status);
        args[n++] = cmm_sym(f, a2c_literal(A, "\n"));
        cmm_expr(f, cmm_call(f, "_lcompilers_print_error", CMM_VOID, args, n,
            true));
    }
    cmm_expr(f, cmm_call(f, "_lfortran_internal_alloc_finalize", CMM_VOID,
        nullptr, 0, false));
    int32_t e = code != nullptr ? cmm_var(f, status) : cmm_int(f, error ? 1 : 0);
    cmm_expr(f, cmm_call(f, "exit", CMM_VOID, &e, 1, false));
}

static void a2c_stmt(A2C *A, ASR::stmt_t *st) {
    CmmFun *f = A->f;
    const Location &loc = st->base.loc;
    switch (st->type) {
        case ASR::stmtType::Assignment:
            a2c_assign(A, ASR::down_cast<ASR::Assignment_t>(st));
            break;
        case ASR::stmtType::If: {
            ASR::If_t *x = ASR::down_cast<ASR::If_t>(st);
            int32_t test = a2c_expr(A, x->m_test);
            if (test < 0) return;
            cmm_if(f, test);
            a2c_stmts(A, x->m_body, x->n_body);
            if (x->n_orelse > 0) {
                cmm_else(f);
                a2c_stmts(A, x->m_orelse, x->n_orelse);
            }
            cmm_end(f);
            break;
        }
        case ASR::stmtType::WhileLoop:
            a2c_while(A, ASR::down_cast<ASR::WhileLoop_t>(st));
            break;
        case ASR::stmtType::DoLoop:
            a2c_doloop(A, ASR::down_cast<ASR::DoLoop_t>(st));
            break;
        case ASR::stmtType::Exit:
            a2c_loopjump(A, ASR::down_cast<ASR::Exit_t>(st)->m_stmt_name, false,
                loc);
            break;
        case ASR::stmtType::Cycle:
            a2c_loopjump(A, ASR::down_cast<ASR::Cycle_t>(st)->m_stmt_name, true,
                loc);
            break;
        case ASR::stmtType::Return:
            a2c_return(A);
            break;
        case ASR::stmtType::Stop:
            a2c_stop(A, ASR::down_cast<ASR::Stop_t>(st)->m_code, false, loc);
            break;
        case ASR::stmtType::ErrorStop:
            a2c_stop(A, ASR::down_cast<ASR::ErrorStop_t>(st)->m_code, true, loc);
            break;
        case ASR::stmtType::SubroutineCall: {
            ASR::SubroutineCall_t *x = ASR::down_cast<ASR::SubroutineCall_t>(st);
            if (x->m_dt != nullptr) {
                a2c_fail(A, loc, "a type-bound call");
                return;
            }
            int32_t r = a2c_call(A, x->m_name, x->m_args, x->n_args, loc);
            if (r >= 0) cmm_expr(f, r);
            break;
        }
        default:
            a2c_fail(A, loc, "this statement (ASR stmt "
                + std::to_string((int)st->type) + ")");
            break;
    }
}

static void a2c_stmts(A2C *A, ASR::stmt_t **body, size_t n) {
    if (A->depth >= A2C_MAXDEPTH) {
        if (n > 0) a2c_fail(A, body[0]->base.loc, "nesting this deep");
        return;
    }
    A->depth++;
    for (size_t k = 0; k < n && !A->failed; k++) {
        a2c_stmt(A, body[k]);
    }
    A->depth--;
}

static void a2c_data(A2C *A, const ASR::Variable_t *v, const A2CType *T,
        const char *sym, bool global) {
    CmmProg *p = A->prog;
    ASR::expr_t *value = v->m_value;
    cmm_dalign(p, T->size);
    cmm_dsymbol(p, sym, global);
    if (!a2c_isconst(value)) {
        cmm_dskip(p, T->size);
        return;
    }
    if (ASR::is_a<ASR::RealConstant_t>(*value)) {
        cmm_dflt(p, T->size == 4 ? CMM_DSINGLE : CMM_DDOUBLE,
            ASR::down_cast<ASR::RealConstant_t>(value)->m_r);
        return;
    }
    int64_t n = ASR::is_a<ASR::IntegerConstant_t>(*value)
        ? ASR::down_cast<ASR::IntegerConstant_t>(value)->m_n
        : (ASR::down_cast<ASR::LogicalConstant_t>(value)->m_value ? 1 : 0);
    CmmDataKind kind = T->size == 1 ? CMM_DINT8 : (T->size == 2 ? CMM_DINT16
        : (T->size == 4 ? CMM_DINT32 : CMM_DINT64));
    cmm_dint(p, kind, n);
}

static void a2c_static(A2C *A, const ASR::Variable_t *v, bool define,
        bool global, bool local) {
    A2CType T;
    if (!a2c_type(v->m_type, &T) || !a2c_plain(v)) return;
    if (v->m_storage == ASR::storage_typeType::Parameter) return;
    A2CVar s;
    s.kind = A2C_GLOBAL;
    s.id = -1;
    s.sym = a2c_str(A, a2c_scope_prefix((const ASR::symbol_t*)v) + v->m_name);
    if (define) a2c_data(A, v, &T, s.sym, global);
    if (local) {
        A->locals[v] = s;
    } else {
        A->globals[v] = s;
    }
}

static void a2c_locals(A2C *A, SymbolTable *symtab) {
    for (auto &item : symtab->get_scope()) {
        if (!ASR::is_a<ASR::Variable_t>(*item.second)) continue;
        const ASR::Variable_t *v = ASR::down_cast<ASR::Variable_t>(item.second);
        A2CType T;
        if (A->locals.find(v) != A->locals.end()) continue;
        if (!a2c_type(v->m_type, &T) || !a2c_plain(v)) continue;
        if (v->m_storage == ASR::storage_typeType::Parameter) continue;
        if (v->m_storage == ASR::storage_typeType::Save) {
            a2c_static(A, v, true, false, true);
            continue;
        }
        if (v->m_storage != ASR::storage_typeType::Default) continue;
        A2CVar s;
        s.kind = A2C_SLOT;
        s.id = cmm_newslot(A->f, T.size, T.size);
        s.sym = nullptr;
        A->locals[v] = s;
        if (a2c_isconst(v->m_value)) {
            cmm_store(A->f, (CmmChunk)T.chunk, cmm_slot(A->f, s.id),
                a2c_const(A, v->m_value));
        }
    }
}

static void a2c_begin(A2C *A, const char *name, CmmType ret, bool global) {
    A->f = cmm_fun(A->prog, name, ret, global);
    A->locals.clear();
    A->loops.n = 0;
    A->depth = 0;
    A->retvar = nullptr;
}

static void a2c_end(A2C *A, const Location &loc) {
    if (!A->failed && !cmm_done(A->f)) {
        A->diag->add(diag::Diagnostic(
            std::string("native backend: internal error: ") + A->f->err,
            diag::Level::Error, diag::Stage::CodeGen,
            {diag::Label("", {loc})}));
        A->failed = true;
    }
}

static void a2c_function(A2C *A, ASR::Function_t *fn) {
    A2CType T;
    const Location &loc = fn->base.base.loc;
    CmmType ret = CMM_VOID;
    const ASR::Variable_t *retvar = nullptr;
    if (fn->m_return_var != nullptr) {
        retvar = a2c_variable(fn->m_return_var);
        if (retvar == nullptr || !a2c_type(retvar->m_type, &T)) {
            a2c_fail(A, loc, "a function result of this type");
            return;
        }
        ret = (CmmType)T.ty;
    }
    a2c_begin(A, a2c_fname(A, fn), ret, a2c_fglobal(fn));
    A->retvar = retvar;
    CmmFun *f = A->f;

    Vec<int32_t> byval;
    byval.reserve(*A->al, fn->n_args);
    for (size_t k = 0; k < fn->n_args; k++) {
        const ASR::Variable_t *v = a2c_variable(fn->m_args[k]);
        bool known = v != nullptr && a2c_type(v->m_type, &T);
        int32_t p = -1;
        if (v != nullptr && v->m_value_attr) {
            if (!known) {
                a2c_fail(A, loc, "a by-value argument of this type");
                return;
            }
            p = cmm_param(f, (CmmType)T.ty, v->m_name);
        } else {
            p = cmm_param(f, CMM_INT, v != nullptr ? v->m_name : "proc");
            if (known) {
                A2CVar s;
                s.kind = A2C_REF;
                s.id = p;
                s.sym = nullptr;
                A->locals[v] = s;
            }
        }
        byval.push_back(*A->al, p);
    }
    for (size_t k = 0; k < fn->n_args; k++) {
        const ASR::Variable_t *v = a2c_variable(fn->m_args[k]);
        if (v == nullptr || !v->m_value_attr) continue;
        a2c_type(v->m_type, &T);
        A2CVar s;
        s.kind = A2C_SLOT;
        s.id = cmm_newslot(f, T.size, T.size);
        s.sym = nullptr;
        A->locals[v] = s;
        cmm_store(f, (CmmChunk)T.chunk, cmm_slot(f, s.id),
            cmm_var(f, byval.p[k]));
    }
    a2c_locals(A, fn->m_symtab);
    a2c_stmts(A, fn->m_body, fn->n_body);
    if (!A->failed) a2c_return(A);
    a2c_end(A, loc);
}

static void a2c_program(A2C *A, ASR::Program_t *x) {
    const Location &loc = x->base.base.loc;
    a2c_begin(A, "main", CMM_INT, true);
    CmmFun *f = A->f;
    int32_t args[2];
    int32_t argc = cmm_param(f, CMM_INT, "argc");
    int32_t argv = cmm_param(f, CMM_INT, "argv");
    args[0] = cmm_var(f, argc);
    args[1] = cmm_var(f, argv);
    cmm_expr(f, cmm_call(f, "_lpython_call_initial_functions", CMM_VOID, args,
        2, false));
    a2c_locals(A, x->m_symtab);
    a2c_stmts(A, x->m_body, x->n_body);
    if (A->failed) return;
    cmm_expr(f, cmm_call(f, "_lfortran_internal_alloc_finalize", CMM_VOID,
        nullptr, 0, false));
    cmm_return(f, cmm_int(f, 0));
    a2c_end(A, loc);
}

static void a2c_collect(A2C *A, SymbolTable *root,
        Vec<ASR::Program_t*> &programs) {
    Vec<SymbolTable*> work;
    work.reserve(*A->al, 16);
    work.push_back(*A->al, root);
    for (size_t k = 0; k < work.n; k++) {
        for (auto &item : work.p[k]->get_scope()) {
            ASR::symbol_t *s = item.second;
            if (ASR::is_a<ASR::Program_t>(*s)) {
                ASR::Program_t *p = ASR::down_cast<ASR::Program_t>(s);
                programs.push_back(*A->al, p);
                work.push_back(*A->al, p->m_symtab);
            } else if (ASR::is_a<ASR::Module_t>(*s)) {
                ASR::Module_t *m = ASR::down_cast<ASR::Module_t>(s);
                for (auto &mi : m->m_symtab->get_scope()) {
                    if (!ASR::is_a<ASR::Variable_t>(*mi.second)) continue;
                    a2c_static(A, ASR::down_cast<ASR::Variable_t>(mi.second),
                        !m->m_loaded_from_mod, true, false);
                }
                if (!m->m_loaded_from_mod) {
                    work.push_back(*A->al, m->m_symtab);
                }
            } else if (ASR::is_a<ASR::Function_t>(*s)) {
                ASR::Function_t *fn = ASR::down_cast<ASR::Function_t>(s);
                ASR::FunctionType_t *ft = ASRUtils::get_FunctionType(fn);
                if (ft->m_deftype != ASR::deftypeType::Implementation) continue;
                A->funs.push_back(*A->al, fn);
                work.push_back(*A->al, fn->m_symtab);
            }
        }
    }
}

CmmProg *asr_to_cmm(Allocator &al, ASR::TranslationUnit_t &asr,
        diag::Diagnostics &diagnostics) {
    A2C A;
    A.al = &al;
    A.prog = cmm_prog(al);
    A.f = nullptr;
    A.diag = &diagnostics;
    A.failed = false;
    A.depth = 0;
    A.nstrings = 0;
    A.retvar = nullptr;
    A.loops.reserve(al, 8);
    A.funs.reserve(al, 16);
    Vec<ASR::Program_t*> programs;
    programs.reserve(al, 1);
    a2c_collect(&A, asr.m_symtab, programs);
    for (size_t k = 0; k < A.funs.n && !A.failed; k++) {
        a2c_function(&A, A.funs.p[k]);
    }
    for (size_t k = 0; k < programs.n && !A.failed; k++) {
        a2c_program(&A, programs.p[k]);
    }
    return A.failed ? nullptr : A.prog;
}

}
