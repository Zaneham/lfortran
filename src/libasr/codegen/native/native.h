#ifndef LFORTRAN_NATIVE_H
#define LFORTRAN_NATIVE_H

#include <string>

#include <libasr/codegen/native/cmm.h>
#include <libasr/codegen/native/mach.h>

namespace LCompilers {

bool native_compile(Allocator &al, const CmmProg *p, MachArch arch,
        std::string &out, std::string &err);

}

#endif
