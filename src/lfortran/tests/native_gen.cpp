#include <cstdio>
#include <string>

#include <libasr/codegen/native/native.h>

using namespace LCompilers;

static int32_t V(CmmFun *f, int32_t v) { return cmm_var(f, v); }
static int32_t I(CmmFun *f, int64_t i) { return cmm_int(f, i); }

static void t_add(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_add", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t b = cmm_param(f, CMM_INT, "b");
    cmm_return(f, cmm_op2(f, CMM_ADDI, V(f, a), V(f, b)));
    cmm_done(f);
}

static void t_fact(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_fact", CMM_INT, true);
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t r = cmm_local(f, CMM_INT, "r");
    int32_t loop = cmm_label(f);
    int32_t done = cmm_label(f);
    cmm_assign(f, r, I(f, 1));
    cmm_catch(f);
    cmm_exit(f, loop);
    cmm_handler(f, loop);
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_LE, V(f, n), I(f, 1)));
    cmm_exit(f, done);
    cmm_end(f);
    cmm_assign(f, r, cmm_op2(f, CMM_MULI, V(f, r), V(f, n)));
    cmm_assign(f, n, cmm_op2(f, CMM_SUBI, V(f, n), I(f, 1)));
    cmm_exit(f, loop);
    cmm_handler(f, done);
    cmm_end(f);
    cmm_return(f, V(f, r));
    cmm_done(f);
}

static void t_fib(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_fib", CMM_INT, true);
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t a = cmm_local(f, CMM_INT, "a");
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_LT, V(f, n), I(f, 2)));
    cmm_return(f, V(f, n));
    cmm_end(f);
    int32_t arg = cmm_op2(f, CMM_SUBI, V(f, n), I(f, 1));
    cmm_assign(f, a, cmm_call(f, "t_fib", CMM_INT, &arg, 1, false));
    arg = cmm_op2(f, CMM_SUBI, V(f, n), I(f, 2));
    int32_t b = cmm_call(f, "t_fib", CMM_INT, &arg, 1, false);
    cmm_return(f, cmm_op2(f, CMM_ADDI, V(f, a), b));
    cmm_done(f);
}

static void t_sum(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_sum", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t i = cmm_local(f, CMM_INT, "i");
    int32_t s = cmm_local(f, CMM_INT, "s");
    int32_t loop = cmm_label(f);
    int32_t done = cmm_label(f);
    cmm_assign(f, i, I(f, 0));
    cmm_assign(f, s, I(f, 0));
    cmm_catch(f);
    cmm_exit(f, loop);
    cmm_handler(f, loop);
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_GE, V(f, i), V(f, n)));
    cmm_exit(f, done);
    cmm_end(f);
    int32_t addr = cmm_op2(f, CMM_ADDI, V(f, a),
        cmm_op2(f, CMM_LSL, V(f, i), I(f, 2)));
    cmm_assign(f, s, cmm_op2(f, CMM_ADDI, V(f, s), cmm_load(f, CMM_S32, addr)));
    cmm_assign(f, i, cmm_op2(f, CMM_ADDI, V(f, i), I(f, 1)));
    cmm_exit(f, loop);
    cmm_handler(f, done);
    cmm_end(f);
    cmm_return(f, V(f, s));
    cmm_done(f);
}

static void t_dot(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_dot", CMM_F64, true);
    int32_t x = cmm_param(f, CMM_INT, "x");
    int32_t y = cmm_param(f, CMM_INT, "y");
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t i = cmm_local(f, CMM_INT, "i");
    int32_t s = cmm_local(f, CMM_F64, "s");
    int32_t loop = cmm_label(f);
    int32_t done = cmm_label(f);
    cmm_assign(f, i, I(f, 0));
    cmm_assign(f, s, cmm_flt(f, CMM_F64, 0.0));
    cmm_catch(f);
    cmm_exit(f, loop);
    cmm_handler(f, loop);
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_GE, V(f, i), V(f, n)));
    cmm_exit(f, done);
    cmm_end(f);
    int32_t xi = cmm_load(f, CMM_DOUBLE, cmm_op2(f, CMM_ADDI, V(f, x),
        cmm_op2(f, CMM_MULI, V(f, i), I(f, 8))));
    int32_t yi = cmm_load(f, CMM_DOUBLE, cmm_op2(f, CMM_ADDI, V(f, y),
        cmm_op2(f, CMM_MULI, V(f, i), I(f, 8))));
    cmm_assign(f, s, cmm_op2(f, CMM_ADDF, V(f, s), cmm_op2(f, CMM_MULF, xi, yi)));
    cmm_assign(f, i, cmm_op2(f, CMM_ADDI, V(f, i), I(f, 1)));
    cmm_exit(f, loop);
    cmm_handler(f, done);
    cmm_end(f);
    cmm_return(f, V(f, s));
    cmm_done(f);
}

static void t_saxpy(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_saxpy", CMM_VOID, true);
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t a = cmm_param(f, CMM_F32, "a");
    int32_t x = cmm_param(f, CMM_INT, "x");
    int32_t y = cmm_param(f, CMM_INT, "y");
    int32_t i = cmm_local(f, CMM_INT, "i");
    int32_t loop = cmm_label(f);
    int32_t done = cmm_label(f);
    cmm_assign(f, i, I(f, 0));
    cmm_catch(f);
    cmm_exit(f, loop);
    cmm_handler(f, loop);
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_GE, V(f, i), V(f, n)));
    cmm_exit(f, done);
    cmm_end(f);
    int32_t ya = cmm_op2(f, CMM_ADDI, V(f, y),
        cmm_op2(f, CMM_LSL, V(f, i), I(f, 2)));
    int32_t xi = cmm_load(f, CMM_SINGLE, cmm_op2(f, CMM_ADDI, V(f, x),
        cmm_op2(f, CMM_LSL, V(f, i), I(f, 2))));
    int32_t yi = cmm_load(f, CMM_SINGLE, cmm_op2(f, CMM_ADDI, V(f, y),
        cmm_op2(f, CMM_LSL, V(f, i), I(f, 2))));
    cmm_store(f, CMM_SINGLE, ya, cmm_op2(f, CMM_ADDF,
        cmm_op2(f, CMM_MULF, V(f, a), xi), yi));
    cmm_assign(f, i, cmm_op2(f, CMM_ADDI, V(f, i), I(f, 1)));
    cmm_exit(f, loop);
    cmm_handler(f, done);
    cmm_end(f);
    cmm_done(f);
}

static void t_divmod(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_divmod", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t b = cmm_param(f, CMM_INT, "b");
    int32_t q = cmm_op2(f, CMM_DIVI, V(f, a), V(f, b));
    int32_t q1000 = cmm_op2(f, CMM_MULI, q, I(f, 1000));
    int32_t r = cmm_op2(f, CMM_MODI, V(f, a), V(f, b));
    cmm_return(f, cmm_op2(f, CMM_ADDI, q1000, r));
    cmm_done(f);
}

static void t_shift(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_shift", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t s = cmm_param(f, CMM_INT, "s");
    int32_t l = cmm_op2(f, CMM_LSL, V(f, a), V(f, s));
    int32_t r = cmm_op2(f, CMM_LSR, V(f, a), I(f, 3));
    int32_t x = cmm_op2(f, CMM_XOR, l, r);
    int32_t ar = cmm_op2(f, CMM_ASR, V(f, a), V(f, s));
    int32_t o = cmm_op2(f, CMM_OR, cmm_op2(f, CMM_AND, ar, I(f, 255)), I(f, 256));
    cmm_return(f, cmm_op2(f, CMM_SUBI, x, o));
    cmm_done(f);
}

static void t_cmp(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_cmp", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t b = cmm_param(f, CMM_INT, "b");
    int32_t lt = cmm_cmp(f, CMM_CMPI, CMM_LT, V(f, a), V(f, b));
    int32_t eq = cmm_op2(f, CMM_LSL,
        cmm_cmp(f, CMM_CMPI, CMM_EQ, V(f, a), V(f, b)), I(f, 1));
    int32_t ult = cmm_op2(f, CMM_LSL,
        cmm_cmp(f, CMM_CMPU, CMM_LT, V(f, a), V(f, b)), I(f, 2));
    int32_t gt5 = cmm_op2(f, CMM_LSL,
        cmm_cmp(f, CMM_CMPI, CMM_LT, I(f, 5), V(f, a)), I(f, 3));
    cmm_return(f, cmm_op2(f, CMM_OR, cmm_op2(f, CMM_OR, lt, eq),
        cmm_op2(f, CMM_OR, ult, gt5)));
    cmm_done(f);
}

static void t_fcmp(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_fcmp", CMM_INT, true);
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t y = cmm_param(f, CMM_F64, "y");
    int32_t r = cmm_local(f, CMM_INT, "r");
    static const CmmCmp cmps[6] = {
        CMM_EQ, CMM_NE, CMM_LT, CMM_LE, CMM_GT, CMM_GE
    };
    cmm_assign(f, r, I(f, 0));
    for (int32_t k = 0; k < 6; k++) {
        int32_t bit = cmm_op2(f, CMM_LSL,
            cmm_cmp(f, CMM_CMPF, cmps[k], V(f, x), V(f, y)), I(f, k));
        cmm_assign(f, r, cmm_op2(f, CMM_OR, V(f, r), bit));
        cmm_if(f, cmm_cmp(f, CMM_CMPF, cmps[k], V(f, x), V(f, y)));
        cmm_assign(f, r, cmm_op2(f, CMM_OR, V(f, r), I(f, 64 << k)));
        cmm_end(f);
    }
    cmm_return(f, V(f, r));
    cmm_done(f);
}

static void t_math(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_math", CMM_F64, true);
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t arg = V(f, x);
    int32_t root = cmm_call(f, "sqrt", CMM_F64, &arg, 1, false);
    int32_t args[2];
    args[0] = V(f, x);
    args[1] = cmm_flt(f, CMM_F64, 2.0);
    int32_t sq = cmm_call(f, "pow", CMM_F64, args, 2, false);
    cmm_return(f, cmm_op2(f, CMM_ADDF, root, sq));
    cmm_done(f);
}

static void t_print(CmmProg *p) {
    static const char fmt[] = "native %ld %g %s\n";
    static const char word[] = "says hello";
    cmm_dsymbol(p, "t_print_fmt", false);
    cmm_dstring(p, fmt, sizeof(fmt));
    cmm_dsymbol(p, "t_print_word", false);
    cmm_dstring(p, word, sizeof(word));
    CmmFun *f = cmm_fun(p, "t_print", CMM_INT, true);
    int32_t i = cmm_param(f, CMM_INT, "i");
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t args[4];
    args[0] = cmm_sym(f, "t_print_fmt");
    args[1] = V(f, i);
    args[2] = V(f, x);
    args[3] = cmm_sym(f, "t_print_word");
    cmm_return(f, cmm_ext(f, CMM_SEXT, 32,
        cmm_call(f, "printf", CMM_INT, args, 4, true)));
    cmm_done(f);
}

static void t_many(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_many", CMM_F64, true);
    int32_t iv[10];
    int32_t fv[10];
    char name[8];
    for (int32_t k = 0; k < 10; k++) {
        snprintf(name, sizeof(name), "i%d", k);
        iv[k] = cmm_param(f, CMM_INT, name);
        snprintf(name, sizeof(name), "x%d", k);
        fv[k] = cmm_param(f, CMM_F64, name);
    }
    int32_t s = cmm_local(f, CMM_F64, "s");
    cmm_assign(f, s, cmm_flt(f, CMM_F64, 0.0));
    for (int32_t k = 0; k < 10; k++) {
        int32_t w = cmm_conv(f, CMM_FLTOFINT, CMM_F64,
            cmm_op2(f, CMM_MULI, V(f, iv[k]), I(f, k + 1)));
        int32_t t = cmm_op2(f, CMM_MULF, w, V(f, fv[k]));
        cmm_assign(f, s, cmm_op2(f, CMM_ADDF, V(f, s), t));
    }
    cmm_return(f, V(f, s));
    cmm_done(f);
}

static void t_callmany(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_callmany", CMM_F64, true);
    int32_t base = cmm_param(f, CMM_INT, "base");
    int32_t args[20];
    for (int32_t k = 0; k < 10; k++) {
        args[2 * k] = cmm_op2(f, CMM_ADDI, V(f, base), I(f, k));
        args[2 * k + 1] = cmm_flt(f, CMM_F64, 0.5 * (k + 1));
    }
    int32_t r = cmm_call(f, "t_many", CMM_F64, args, 20, false);
    args[0] = cmm_sym(f, "c_many");
    for (int32_t k = 0; k < 10; k++) {
        args[k + 1] = cmm_op2(f, CMM_SUBI, V(f, base), I(f, k));
    }
    int32_t fn = args[0];
    int32_t c = cmm_callind(f, fn, CMM_INT, &args[1], 10, false);
    cmm_return(f, cmm_op2(f, CMM_ADDF, r, cmm_conv(f, CMM_FLTOFINT, CMM_F64, c)));
    cmm_done(f);
}

static void t_spill(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_spill", CMM_F64, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t iv[24];
    int32_t fv[24];
    char name[8];
    for (int32_t k = 0; k < 24; k++) {
        snprintf(name, sizeof(name), "i%d", k);
        iv[k] = cmm_local(f, CMM_INT, name);
        snprintf(name, sizeof(name), "x%d", k);
        fv[k] = cmm_local(f, CMM_F64, name);
        cmm_assign(f, iv[k], cmm_op2(f, CMM_MULI, V(f, a), I(f, k + 1)));
        cmm_assign(f, fv[k], cmm_op2(f, CMM_MULF, V(f, x),
            cmm_flt(f, CMM_F64, k + 1.0)));
    }
    int32_t arg = V(f, x);
    int32_t s = cmm_local(f, CMM_F64, "s");
    int32_t t = cmm_local(f, CMM_INT, "t");
    cmm_assign(f, s, cmm_call(f, "sqrt", CMM_F64, &arg, 1, false));
    cmm_assign(f, t, I(f, 0));
    for (int32_t k = 0; k < 24; k++) {
        cmm_assign(f, t, cmm_op2(f, CMM_ADDI, V(f, t),
            cmm_op2(f, CMM_XOR, V(f, iv[k]), V(f, iv[23 - k]))));
        cmm_assign(f, s, cmm_op2(f, CMM_ADDF, V(f, s),
            cmm_op2(f, CMM_DIVF, V(f, fv[k]), V(f, fv[23 - k]))));
    }
    cmm_assign(f, t, cmm_op2(f, CMM_MODI, V(f, t), V(f, iv[6])));
    cmm_assign(f, t, cmm_op2(f, CMM_LSL, V(f, t),
        cmm_op2(f, CMM_AND, V(f, iv[2]), I(f, 3))));
    cmm_return(f, cmm_op2(f, CMM_ADDF, V(f, s),
        cmm_conv(f, CMM_FLTOFINT, CMM_F64, V(f, t))));
    cmm_done(f);
}

static void t_ext(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_ext", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t s8 = cmm_ext(f, CMM_SEXT, 8, V(f, a));
    int32_t z16 = cmm_ext(f, CMM_ZEXT, 16, V(f, a));
    int32_t s32 = cmm_ext(f, CMM_SEXT, 32, V(f, a));
    int32_t z32 = cmm_ext(f, CMM_ZEXT, 32, V(f, a));
    cmm_return(f, cmm_op2(f, CMM_ADDI, cmm_op2(f, CMM_ADDI, s8, z16),
        cmm_op2(f, CMM_XOR, s32, z32)));
    cmm_done(f);
}

static void t_conv(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_conv", CMM_INT, true);
    int32_t i = cmm_param(f, CMM_INT, "i");
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t y = cmm_param(f, CMM_F32, "y");
    int32_t fi = cmm_conv(f, CMM_FLTOFINT, CMM_F32, V(f, i));
    int32_t half = cmm_op2(f, CMM_MULF, fi, cmm_flt(f, CMM_F32, 0.5));
    int32_t sum = cmm_op2(f, CMM_ADDF, half, V(f, y));
    int32_t wide = cmm_conv(f, CMM_FLTCONV, CMM_F64, sum);
    int32_t narrow = cmm_conv(f, CMM_FLTCONV, CMM_F32, V(f, x));
    int32_t back = cmm_conv(f, CMM_FLTCONV, CMM_F64, narrow);
    int32_t total = cmm_op2(f, CMM_SUBF, cmm_op2(f, CMM_ADDF, wide, back),
        cmm_op1(f, CMM_ABSF, cmm_op1(f, CMM_NEGF, cmm_flt(f, CMM_F64, 1.25))));
    cmm_return(f, cmm_conv(f, CMM_INTOFFLT, CMM_INT, total));
    cmm_done(f);
}

static void t_neg(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_neg", CMM_F32, true);
    int32_t x = cmm_param(f, CMM_F32, "x");
    cmm_return(f, cmm_op1(f, CMM_NEGF, cmm_op1(f, CMM_ABSF, V(f, x))));
    cmm_done(f);
}

static void t_global(CmmProg *p) {
    cmm_dalign(p, 8);
    cmm_dsymbol(p, "t_counter", true);
    cmm_dint(p, CMM_DINT64, 40);
    cmm_dint(p, CMM_DINT32, -7);
    cmm_dint(p, CMM_DINT16, 300);
    cmm_dint(p, CMM_DINT8, -2);
    cmm_dskip(p, 1);
    cmm_dflt(p, CMM_DDOUBLE, 2.5);
    cmm_dflt(p, CMM_DSINGLE, 1.5);
    cmm_dskip(p, 4);
    cmm_daddress(p, "t_counter");
    CmmFun *f = cmm_fun(p, "t_global", CMM_F64, true);
    int32_t n = cmm_local(f, CMM_INT, "n");
    cmm_store(f, CMM_W64, cmm_sym(f, "t_counter"), cmm_op2(f, CMM_ADDI,
        cmm_load(f, CMM_W64, cmm_sym(f, "t_counter")), I(f, 2)));
    int32_t self = cmm_load(f, CMM_W64,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 32)));
    cmm_assign(f, n, cmm_load(f, CMM_W64, self));
    cmm_assign(f, n, cmm_op2(f, CMM_ADDI, V(f, n), cmm_load(f, CMM_S32,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 8)))));
    cmm_assign(f, n, cmm_op2(f, CMM_ADDI, V(f, n), cmm_load(f, CMM_U16,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 12)))));
    cmm_assign(f, n, cmm_op2(f, CMM_ADDI, V(f, n), cmm_load(f, CMM_S8,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 14)))));
    cmm_store(f, CMM_S8, cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"),
        I(f, 15)), I(f, 9));
    cmm_assign(f, n, cmm_op2(f, CMM_ADDI, V(f, n), cmm_load(f, CMM_U8,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 15)))));
    int32_t d = cmm_load(f, CMM_DOUBLE,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 16)));
    int32_t s = cmm_conv(f, CMM_FLTCONV, CMM_F64, cmm_load(f, CMM_SINGLE,
        cmm_op2(f, CMM_ADDI, cmm_sym(f, "t_counter"), I(f, 24))));
    cmm_return(f, cmm_op2(f, CMM_ADDF, cmm_op2(f, CMM_ADDF, d, s),
        cmm_conv(f, CMM_FLTOFINT, CMM_F64, V(f, n))));
    cmm_done(f);
}

static void t_big(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_big", CMM_INT, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t x = cmm_op2(f, CMM_XOR, V(f, a), I(f, 0x123456789abcdef0LL));
    cmm_return(f, cmm_op2(f, CMM_ADDI, x, I(f, -5000000000LL)));
    cmm_done(f);
}

static void t_loop(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_loop", CMM_INT, true);
    int32_t n = cmm_param(f, CMM_INT, "n");
    int32_t i = cmm_local(f, CMM_INT, "i");
    int32_t s = cmm_local(f, CMM_INT, "s");
    int32_t acc[20];
    char name[8];
    int32_t loop = cmm_label(f);
    int32_t done = cmm_label(f);
    for (int32_t k = 0; k < 20; k++) {
        snprintf(name, sizeof(name), "a%d", k);
        acc[k] = cmm_local(f, CMM_INT, name);
        cmm_assign(f, acc[k], I(f, k));
    }
    cmm_assign(f, i, I(f, 0));
    cmm_catch(f);
    cmm_exit(f, loop);
    cmm_handler(f, loop);
    cmm_if(f, cmm_cmp(f, CMM_CMPI, CMM_GE, V(f, i), V(f, n)));
    cmm_exit(f, done);
    cmm_end(f);
    for (int32_t k = 0; k < 20; k++) {
        int32_t arg = cmm_op2(f, CMM_ADDI, V(f, i), I(f, k));
        int32_t c = cmm_call(f, "c_twice", CMM_INT, &arg, 1, false);
        int32_t t = cmm_op2(f, CMM_MULI, V(f, acc[(k + 7) % 20]), I(f, 3));
        cmm_assign(f, acc[k], cmm_op2(f, CMM_ADDI, V(f, acc[k]),
            cmm_op2(f, CMM_XOR, c, t)));
    }
    cmm_assign(f, i, cmm_op2(f, CMM_ADDI, V(f, i), I(f, 1)));
    cmm_exit(f, loop);
    cmm_handler(f, done);
    cmm_end(f);
    cmm_assign(f, s, I(f, 0));
    for (int32_t k = 0; k < 20; k++) {
        cmm_assign(f, s, cmm_op2(f, CMM_ADDI, V(f, s),
            cmm_op2(f, CMM_MULI, V(f, acc[k]), I(f, k + 1))));
    }
    cmm_return(f, V(f, s));
    cmm_done(f);
}

static void t_slot(CmmProg *p) {
    CmmFun *f = cmm_fun(p, "t_slot", CMM_F64, true);
    int32_t a = cmm_param(f, CMM_INT, "a");
    int32_t x = cmm_param(f, CMM_F64, "x");
    int32_t i = cmm_local(f, CMM_INT, "i");
    int32_t one = cmm_newslot(f, 4, 4);
    int32_t arr = cmm_newslot(f, 32, 8);
    int32_t dbl = cmm_newslot(f, 8, 16);
    cmm_store(f, CMM_S32, cmm_slot(f, one), cmm_op2(f, CMM_ADDI, V(f, a), I(f, 1)));
    cmm_store(f, CMM_DOUBLE, cmm_slot(f, dbl), V(f, x));
    for (int32_t k = 0; k < 4; k++) {
        cmm_store(f, CMM_W64, cmm_op2(f, CMM_ADDI, cmm_slot(f, arr), I(f, 8 * k)),
            cmm_op2(f, CMM_MULI, V(f, a), I(f, k + 2)));
    }
    cmm_assign(f, i, cmm_load(f, CMM_S32, cmm_slot(f, one)));
    int32_t args[3];
    args[0] = cmm_slot(f, arr);
    args[1] = cmm_op2(f, CMM_ADDI, cmm_slot(f, arr),
        cmm_op2(f, CMM_LSL, cmm_op2(f, CMM_AND, V(f, i), I(f, 3)), I(f, 3)));
    args[2] = cmm_slot(f, dbl);
    int32_t r = cmm_call(f, "c_slots", CMM_F64, args, 3, false);
    cmm_return(f, cmm_op2(f, CMM_ADDF, r, cmm_load(f, CMM_DOUBLE, cmm_slot(f, dbl))));
    cmm_done(f);
}

int main(int argc, char **argv) {
    Allocator al(64 * 1024);
    CmmProg *p = cmm_prog(al);
    t_add(p);
    t_fact(p);
    t_fib(p);
    t_sum(p);
    t_dot(p);
    t_saxpy(p);
    t_divmod(p);
    t_shift(p);
    t_cmp(p);
    t_fcmp(p);
    t_math(p);
    t_print(p);
    t_many(p);
    t_callmany(p);
    t_spill(p);
    t_ext(p);
    t_conv(p);
    t_neg(p);
    t_global(p);
    t_big(p);
    t_loop(p);
    t_slot(p);

    std::string out;
    std::string err;
    if (argc > 1 && std::string(argv[1]) == "--cmm") {
        cmm_print(p, out);
        fputs(out.c_str(), stdout);
        return 0;
    }
    if (!native_compile(al, p, MACH_AMD64, out, err)) {
        fprintf(stderr, "native_gen: %s\n", err.c_str());
        return 1;
    }
    fputs(out.c_str(), stdout);
    return 0;
}
