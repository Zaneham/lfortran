#ifndef LFORTRAN_NATIVE_CMM_H
#define LFORTRAN_NATIVE_CMM_H

#include <cstdint>
#include <string>

#include <libasr/alloc.h>
#include <libasr/containers.h>

namespace LCompilers {

enum CmmType : uint8_t {
    CMM_VOID,
    CMM_INT,
    CMM_F32,
    CMM_F64
};

enum CmmChunk : uint8_t {
    CMM_S8,
    CMM_U8,
    CMM_S16,
    CMM_U16,
    CMM_S32,
    CMM_U32,
    CMM_W64,
    CMM_SINGLE,
    CMM_DOUBLE
};

enum CmmCmp : uint8_t {
    CMM_EQ,
    CMM_NE,
    CMM_LT,
    CMM_LE,
    CMM_GT,
    CMM_GE
};

enum CmmOp : uint8_t {
    CMM_CONST_INT,
    CMM_CONST_FLT,
    CMM_CONST_SYM,
    CMM_VAR,
    CMM_SLOT,
    CMM_LOAD,
    CMM_ADDI,
    CMM_SUBI,
    CMM_MULI,
    CMM_DIVI,
    CMM_MODI,
    CMM_AND,
    CMM_OR,
    CMM_XOR,
    CMM_LSL,
    CMM_LSR,
    CMM_ASR,
    CMM_CMPI,
    CMM_CMPU,
    CMM_SEXT,
    CMM_ZEXT,
    CMM_NEGF,
    CMM_ABSF,
    CMM_ADDF,
    CMM_SUBF,
    CMM_MULF,
    CMM_DIVF,
    CMM_CMPF,
    CMM_FLTOFINT,
    CMM_INTOFFLT,
    CMM_FLTCONV,
    CMM_TMPADDR,
    CMM_CALL,
    CMM_CALLIND
};

enum CmmStmtKind : uint8_t {
    CMM_ASSIGN,
    CMM_STORE,
    CMM_EXPR,
    CMM_IF,
    CMM_ELSE,
    CMM_CATCH,
    CMM_HANDLER,
    CMM_END,
    CMM_EXIT,
    CMM_RETURN
};

enum CmmDataKind : uint8_t {
    CMM_DSYMBOL,
    CMM_DINT8,
    CMM_DINT16,
    CMM_DINT32,
    CMM_DINT64,
    CMM_DSINGLE,
    CMM_DDOUBLE,
    CMM_DADDRESS,
    CMM_DSTRING,
    CMM_DSKIP,
    CMM_DALIGN
};

struct CmmNode {
    uint8_t op;
    uint8_t ty;
    uint8_t aux;
    uint8_t used;
    int32_t a;
    int32_t b;
    int64_t i;
    double f;
    const char *sym;
};

struct CmmStmt {
    uint8_t kind;
    uint8_t chunk;
    int32_t a;
    int32_t b;
    int32_t lo;
    int32_t hi;
};

struct CmmVar {
    uint8_t ty;
    const char *name;
};

struct CmmSlot {
    int64_t size;
    int32_t align;
};

struct CmmFun {
    Allocator *al;
    const char *name;
    bool global;
    uint8_t ret;
    int32_t nparams;
    int32_t nlabels;
    int32_t stmt_lo;
    Vec<CmmVar> vars;
    Vec<CmmSlot> slots;
    Vec<CmmNode> nodes;
    Vec<int32_t> args;
    Vec<CmmStmt> stmts;
    Vec<uint8_t> open;
    const char *err;
};

struct CmmData {
    uint8_t kind;
    bool global;
    int64_t i;
    double f;
    const char *sym;
};

struct CmmProg {
    Allocator *al;
    Vec<CmmFun*> funs;
    Vec<CmmData> data;
};

CmmProg *cmm_prog(Allocator &al);
CmmFun *cmm_fun(CmmProg *p, const char *name, CmmType ret, bool global);
bool cmm_done(CmmFun *f);

int32_t cmm_param(CmmFun *f, CmmType ty, const char *name);
int32_t cmm_local(CmmFun *f, CmmType ty, const char *name);
int32_t cmm_label(CmmFun *f);
int32_t cmm_newslot(CmmFun *f, int64_t size, int32_t align);

int32_t cmm_int(CmmFun *f, int64_t i);
int32_t cmm_flt(CmmFun *f, CmmType ty, double x);
int32_t cmm_sym(CmmFun *f, const char *sym);
int32_t cmm_var(CmmFun *f, int32_t var);
int32_t cmm_slot(CmmFun *f, int32_t slot);
int32_t cmm_load(CmmFun *f, CmmChunk chunk, int32_t addr);
int32_t cmm_op1(CmmFun *f, CmmOp op, int32_t a);
int32_t cmm_op2(CmmFun *f, CmmOp op, int32_t a, int32_t b);
int32_t cmm_cmp(CmmFun *f, CmmOp op, CmmCmp cmp, int32_t a, int32_t b);
int32_t cmm_ext(CmmFun *f, CmmOp op, int32_t bits, int32_t a);
int32_t cmm_conv(CmmFun *f, CmmOp op, CmmType ty, int32_t a);
int32_t cmm_tmpaddr(CmmFun *f, CmmChunk chunk, int32_t slot, int32_t e);
int32_t cmm_call(CmmFun *f, const char *sym, CmmType ret,
        const int32_t *args, int32_t nargs, bool variadic);
int32_t cmm_callind(CmmFun *f, int32_t fn, CmmType ret,
        const int32_t *args, int32_t nargs, bool variadic);

void cmm_assign(CmmFun *f, int32_t var, int32_t e);
void cmm_store(CmmFun *f, CmmChunk chunk, int32_t addr, int32_t e);
void cmm_expr(CmmFun *f, int32_t e);
void cmm_if(CmmFun *f, int32_t cond);
void cmm_else(CmmFun *f);
void cmm_catch(CmmFun *f);
void cmm_handler(CmmFun *f, int32_t label);
void cmm_end(CmmFun *f);
void cmm_exit(CmmFun *f, int32_t label);
void cmm_return(CmmFun *f, int32_t e);

void cmm_dsymbol(CmmProg *p, const char *sym, bool global);
void cmm_dint(CmmProg *p, CmmDataKind kind, int64_t i);
void cmm_dflt(CmmProg *p, CmmDataKind kind, double x);
void cmm_daddress(CmmProg *p, const char *sym);
void cmm_dstring(CmmProg *p, const char *bytes, int64_t len);
void cmm_dskip(CmmProg *p, int64_t n);
void cmm_dalign(CmmProg *p, int64_t n);

CmmType cmm_chunk_type(uint8_t chunk);
int32_t cmm_nkids(const CmmFun *f, int32_t n);
int32_t cmm_kid(const CmmFun *f, int32_t n, int32_t k);

void cmm_print(const CmmProg *p, std::string &out);

}

#endif
