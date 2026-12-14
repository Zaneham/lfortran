#include <libasr/codegen/native/amd64.h>
#include <libasr/codegen/native/native.h>

namespace LCompilers {

bool native_compile(Allocator &al, const CmmProg *p, MachArch arch,
        std::string &out, std::string &err) {
    if (arch != MACH_AMD64) {
        err = "native: unsupported architecture";
        return false;
    }
    MachTarget *target = al.allocate<MachTarget>(1);
    amd64_target(target);
    Amd64Unit unit;
    amd64_emit_begin(&unit, out);
    for (size_t k = 0; k < p->funs.n; k++) {
        MachFun *mf = nullptr;
        MachLive live;
        bool ok = mach_select(al, target, p->funs.p[k], &mf)
            && mach_liveness(mf, &live)
            && mach_linscan(mf, &live)
            && amd64_emit_fun(&unit, mf, out);
        if (!ok) {
            err = std::string(p->funs.p[k]->name) + ": " + mf->err;
            return false;
        }
    }
    amd64_emit_data(p, out);
    amd64_emit_end(out);
    return true;
}

}
