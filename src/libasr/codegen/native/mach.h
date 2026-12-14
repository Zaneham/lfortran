#ifndef LFORTRAN_NATIVE_MACH_H
#define LFORTRAN_NATIVE_MACH_H

#include <cstdint>
#include <string>

#include <libasr/alloc.h>
#include <libasr/containers.h>
#include <libasr/codegen/native/cmm.h>

namespace LCompilers {

enum MachArch : uint8_t {
    MACH_AMD64
};

enum MachOp : uint8_t {
    MACH_MOVE,
    MACH_CONST_INT,
    MACH_CONST_FLT,
    MACH_CONST_SYM,
    MACH_FRAMEADDR,
    MACH_LOAD,
    MACH_LOADARG,
    MACH_STORE,
    MACH_ADD,
    MACH_SUB,
    MACH_MUL,
    MACH_AND,
    MACH_OR,
    MACH_XOR,
    MACH_SHL,
    MACH_SHR,
    MACH_SAR,
    MACH_X86_CQO,
    MACH_X86_IDIV,
    MACH_CMPSET,
    MACH_CMPBR,
    MACH_SEXT,
    MACH_ZEXT,
    MACH_NEGF,
    MACH_ABSF,
    MACH_ADDF,
    MACH_SUBF,
    MACH_MULF,
    MACH_DIVF,
    MACH_FCMPSET,
    MACH_FCMPBR,
    MACH_FLTOFINT,
    MACH_INTOFFLT,
    MACH_FLTCONV,
    MACH_CALL,
    MACH_CALLIND,
    MACH_LABEL,
    MACH_JMP,
    MACH_RET,
    MACH_TRAP
};

enum MachCc : uint8_t {
    MACH_EQ,
    MACH_NE,
    MACH_LT,
    MACH_LE,
    MACH_GT,
    MACH_GE,
    MACH_ULT,
    MACH_ULE,
    MACH_UGT,
    MACH_UGE
};

enum {
    MACH_IMM = 1,
    MACH_NEGATE = 2,
    MACH_FRAME = 4
};

enum {
    MACH_CLS_INT = 0,
    MACH_CLS_FLT = 1,
    MACH_NOLOC = -1,
    MACH_MAXPHYS = 64
};

struct MachTarget {
    uint8_t arch;
    int32_t nphys;
    uint8_t cls[MACH_MAXPHYS];
    uint64_t allocatable;
    uint64_t callee_saved;
    int32_t norder[2];
    int32_t order[2][MACH_MAXPHYS];
};

struct MachReg {
    uint8_t cls;
    uint8_t ty;
    int32_t loc;
};

struct MachIns {
    uint8_t op;
    uint8_t cc;
    uint8_t ty;
    uint8_t chunk;
    uint8_t flags;
    uint8_t scale;
    int32_t res;
    int32_t arg[3];
    int32_t disp;
    int32_t label;
    int32_t ext_lo;
    int32_t ext_n;
    int64_t imm;
    double f;
    const char *sym;
    uint64_t clob;
};

struct MachFun {
    Allocator *al;
    const MachTarget *target;
    const char *name;
    bool global;
    bool has_call;
    int32_t nlabels;
    int32_t nslots;
    int32_t outgoing;
    int32_t locals;
    uint64_t used_callee;
    Vec<MachReg> regs;
    Vec<MachIns> ins;
    Vec<int32_t> ext;
    const char *err;
};

struct MachLive {
    int32_t nblocks;
    int32_t nwords;
    Vec<int32_t> first;
    Vec<int32_t> last;
    Vec<uint64_t> in;
    Vec<uint64_t> out;
};

MachFun *mach_fun(Allocator &al, const MachTarget *target, const char *name,
        bool global);
int32_t mach_newreg(MachFun *f, uint8_t ty);
int32_t mach_newlabel(MachFun *f);
MachIns *mach_push(MachFun *f, uint8_t op);
void mach_fail(MachFun *f, const char *msg);
void mach_prune(MachFun *f);

int32_t mach_nuses(const MachIns *x);
int32_t mach_use(const MachFun *f, const MachIns *x, int32_t k);
bool mach_tracked(const MachFun *f, int32_t reg);
int32_t mach_slot(int32_t loc);

void mach_print(const MachFun *f, std::string &out);

bool mach_select(Allocator &al, const MachTarget *target, const CmmFun *cf,
        MachFun **out);
bool mach_liveness(MachFun *f, MachLive *live);
bool mach_linscan(MachFun *f, const MachLive *live);

}

#endif
