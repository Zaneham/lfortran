#include <libasr/codegen/native/mach.h>

namespace LCompilers {

static bool live_ends_block(uint8_t op) {
    return op == MACH_JMP || op == MACH_CMPBR || op == MACH_FCMPBR
        || op == MACH_RET || op == MACH_TRAP;
}

static void live_set(uint64_t *bits, int32_t r) {
    bits[r >> 6] |= (uint64_t)1 << (r & 63);
}

static void live_clear(uint64_t *bits, int32_t r) {
    bits[r >> 6] &= ~((uint64_t)1 << (r & 63));
}

static void live_blocks(MachFun *f, MachLive *L, Vec<int32_t> &lblock) {
    Allocator &al = *f->al;
    int32_t n = (int32_t)f->ins.n;
    L->first.reserve(al, 16);
    L->last.reserve(al, 16);
    lblock.reserve(al, (size_t)f->nlabels + 1);
    for (int32_t k = 0; k < f->nlabels; k++) lblock.push_back(al, -1);
    int32_t start = 0;
    for (int32_t i = 0; i < n; i++) {
        uint8_t op = f->ins.p[i].op;
        if (op == MACH_LABEL && i > start) {
            L->first.push_back(al, start);
            L->last.push_back(al, i - 1);
            start = i;
        }
        if (op == MACH_LABEL) {
            int32_t label = f->ins.p[i].label;
            if (label < 0 || label >= f->nlabels || lblock.p[label] >= 0) {
                mach_fail(f, "liveness: bad label");
                return;
            }
            lblock.p[label] = (int32_t)L->first.n;
        }
        if (live_ends_block(op) || i == n - 1) {
            L->first.push_back(al, start);
            L->last.push_back(al, i);
            start = i + 1;
        }
    }
    L->nblocks = (int32_t)L->first.n;
}

static void live_succ(const MachFun *f, const MachLive *L,
        const Vec<int32_t> &lblock, int32_t b, int32_t *s0, int32_t *s1) {
    const MachIns *x = &f->ins.p[L->last.p[b]];
    *s0 = -1;
    *s1 = -1;
    if (x->op == MACH_RET || x->op == MACH_TRAP) return;
    if (x->op == MACH_JMP) {
        *s0 = lblock.p[x->label];
        return;
    }
    if (b + 1 < L->nblocks) *s0 = b + 1;
    if (x->op == MACH_CMPBR || x->op == MACH_FCMPBR) *s1 = lblock.p[x->label];
}

bool mach_liveness(MachFun *f, MachLive *L) {
    Allocator &al = *f->al;
    Vec<int32_t> lblock;
    live_blocks(f, L, lblock);
    if (f->err != nullptr) return false;
    for (size_t i = 0; i < f->ins.n; i++) {
        const MachIns *x = &f->ins.p[i];
        bool jumps = x->op == MACH_JMP || x->op == MACH_CMPBR
            || x->op == MACH_FCMPBR;
        if (jumps && (x->label < 0 || x->label >= f->nlabels
                || lblock.p[x->label] < 0)) {
            mach_fail(f, "liveness: jump to an undefined label");
            return false;
        }
    }

    int32_t nwords = ((int32_t)f->regs.n + 63) / 64;
    size_t total = (size_t)L->nblocks * nwords;
    L->nwords = nwords;
    L->in.reserve(al, total);
    L->out.reserve(al, total);
    for (size_t k = 0; k < total; k++) {
        L->in.push_back(al, 0);
        L->out.push_back(al, 0);
    }
    Vec<uint64_t> live;
    live.reserve(al, nwords);
    for (int32_t w = 0; w < nwords; w++) live.push_back(al, 0);

    bool changed = true;
    int32_t guard = L->nblocks + 2;
    while (changed && guard-- > 0) {
        changed = false;
        for (int32_t b = L->nblocks - 1; b >= 0; b--) {
            uint64_t *out = &L->out.p[(size_t)b * nwords];
            uint64_t *in = &L->in.p[(size_t)b * nwords];
            int32_t s0 = -1;
            int32_t s1 = -1;
            live_succ(f, L, lblock, b, &s0, &s1);
            for (int32_t w = 0; w < nwords; w++) {
                uint64_t v = 0;
                if (s0 >= 0) v |= L->in.p[(size_t)s0 * nwords + w];
                if (s1 >= 0) v |= L->in.p[(size_t)s1 * nwords + w];
                out[w] = v;
                live.p[w] = v;
            }
            for (int32_t i = L->last.p[b]; i >= L->first.p[b]; i--) {
                const MachIns *x = &f->ins.p[i];
                if (mach_tracked(f, x->res)) live_clear(live.p, x->res);
                int32_t nuses = mach_nuses(x);
                for (int32_t k = 0; k < nuses; k++) {
                    int32_t r = mach_use(f, x, k);
                    if (mach_tracked(f, r)) live_set(live.p, r);
                }
            }
            for (int32_t w = 0; w < nwords; w++) {
                if (in[w] != live.p[w]) {
                    in[w] = live.p[w];
                    changed = true;
                }
            }
        }
    }
    if (changed) mach_fail(f, "liveness: no fixpoint");
    return f->err == nullptr;
}

}
