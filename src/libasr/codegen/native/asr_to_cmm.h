#ifndef LFORTRAN_NATIVE_ASR_TO_CMM_H
#define LFORTRAN_NATIVE_ASR_TO_CMM_H

#include <libasr/asr.h>
#include <libasr/diagnostics.h>
#include <libasr/codegen/native/cmm.h>

namespace LCompilers {

CmmProg *asr_to_cmm(Allocator &al, ASR::TranslationUnit_t &asr,
        diag::Diagnostics &diagnostics);

}

#endif
