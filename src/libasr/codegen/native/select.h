#ifndef LFORTRAN_NATIVE_SELECT_H
#define LFORTRAN_NATIVE_SELECT_H

#include <libasr/codegen/native/cmm.h>
#include <libasr/codegen/native/mach.h>

namespace LCompilers {

struct SelOpen {
    uint8_t kind;
    int32_t else_label;
    int32_t end_label;
};

struct Sel {
    Allocator *al;
    const CmmFun *cf;
    MachFun *mf;
    Vec<int32_t> nreg;
    Vec<uint8_t> need;
    Vec<int32_t> vreg;
    Vec<int32_t> slot_off;
    Vec<SelOpen> open;
};

void sel_exprs(Sel *S, const CmmStmt *st);
void sel_move(Sel *S, int32_t src, int32_t dst);

void amd64_sel_params(Sel *S);
void amd64_sel_mark(Sel *S, int32_t n);
void amd64_sel_node(Sel *S, int32_t n);
void amd64_sel_store(Sel *S, const CmmStmt *st);
void amd64_sel_cond(Sel *S, const CmmStmt *st, int32_t label);
void amd64_sel_return(Sel *S, const CmmStmt *st);

}

#endif
