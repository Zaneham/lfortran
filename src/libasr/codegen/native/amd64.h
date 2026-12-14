#ifndef LFORTRAN_NATIVE_AMD64_H
#define LFORTRAN_NATIVE_AMD64_H

#include <string>

#include <libasr/codegen/native/cmm.h>
#include <libasr/codegen/native/mach.h>

namespace LCompilers {

enum {
    AMD64_RAX = 0,
    AMD64_RCX = 1,
    AMD64_RDX = 2,
    AMD64_RBX = 3,
    AMD64_RSP = 4,
    AMD64_RBP = 5,
    AMD64_RSI = 6,
    AMD64_RDI = 7,
    AMD64_R8 = 8,
    AMD64_R9 = 9,
    AMD64_R10 = 10,
    AMD64_R11 = 11,
    AMD64_R12 = 12,
    AMD64_R13 = 13,
    AMD64_R14 = 14,
    AMD64_R15 = 15,
    AMD64_XMM0 = 16,
    AMD64_XMM14 = 30,
    AMD64_XMM15 = 31,
    AMD64_NPHYS = 32
};

struct Amd64Unit {
    int32_t nlabels;
    int32_t nlits;
};

void amd64_target(MachTarget *t);
void amd64_emit_begin(Amd64Unit *u, std::string &out);
bool amd64_emit_fun(Amd64Unit *u, MachFun *f, std::string &out);
void amd64_emit_data(const CmmProg *p, std::string &out);
void amd64_emit_end(std::string &out);

}

#endif
