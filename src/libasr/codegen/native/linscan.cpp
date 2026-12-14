#include <cstdlib>

#include <libasr/codegen/native/mach.h>

namespace LCompilers {

struct LsInterval {
    int32_t reg;
    int32_t lo;
    int32_t hi;
};

struct LsSegment {
    int32_t reg;
    int32_t lo;
    int32_t hi;
};

struct Ls {
    MachFun *f;
    int32_t nphys;
    Vec<int32_t> lo;
    Vec<int32_t> hi;
    Vec<int32_t> open;
    Vec<LsSegment> segs;
    Vec<int32_t> seg_first;
    Vec<int32_t> cursor;
    Vec<LsInterval> ints;
    Vec<int32_t> holder;
    Vec<int32_t> hint;
};

static int ls_cmp_interval(const void *pa, const void *pb) {
    const LsInterval *a = (const LsInterval*)pa;
    const LsInterval *b = (const LsInterval*)pb;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    if (a->reg != b->reg) return a->reg < b->reg ? -1 : 1;
    return 0;
}

static int ls_cmp_segment(const void *pa, const void *pb) {
    const LsSegment *a = (const LsSegment*)pa;
    const LsSegment *b = (const LsSegment*)pb;
    if (a->reg != b->reg) return a->reg < b->reg ? -1 : 1;
    if (a->lo != b->lo) return a->lo < b->lo ? -1 : 1;
    return 0;
}

static void ls_extend(Ls *S, int32_t r, int32_t pos) {
    if (pos < S->lo.p[r]) S->lo.p[r] = pos;
    if (pos > S->hi.p[r]) S->hi.p[r] = pos;
}

static void ls_segment(Ls *S, int32_t p, int32_t lo, int32_t hi) {
    LsSegment s;
    s.reg = p;
    s.lo = lo;
    s.hi = hi;
    S->segs.push_back(*S->f->al, s);
}

static void ls_def(Ls *S, int32_t r, int32_t pos) {
    if (r >= S->nphys) {
        ls_extend(S, r, pos);
        return;
    }
    int32_t end = S->open.p[r];
    ls_segment(S, r, pos, end >= 0 ? end : pos);
    S->open.p[r] = -1;
}

static void ls_use(Ls *S, int32_t r, int32_t pos) {
    if (r >= S->nphys) {
        ls_extend(S, r, pos);
        return;
    }
    if (S->open.p[r] < 0) S->open.p[r] = pos;
}

static void ls_block(Ls *S, const MachLive *L, int32_t b) {
    MachFun *f = S->f;
    int32_t first = L->first.p[b];
    int32_t last = L->last.p[b];
    int32_t nregs = (int32_t)f->regs.n;
    const uint64_t *out = &L->out.p[(size_t)b * L->nwords];
    const uint64_t *in = &L->in.p[(size_t)b * L->nwords];
    for (int32_t r = 0; r < nregs; r++) {
        if (((out[r >> 6] >> (r & 63)) & 1) == 0) continue;
        if (r < S->nphys) {
            mach_fail(f, "linscan: physical register live out of a block");
            return;
        }
        ls_extend(S, r, 2 * last + 1);
    }
    for (int32_t i = last; i >= first; i--) {
        const MachIns *x = &f->ins.p[i];
        if (mach_tracked(f, x->res)) ls_def(S, x->res, 2 * i + 1);
        for (int32_t p = 0; p < S->nphys; p++) {
            if (((x->clob >> p) & 1) == 0 || p == x->res) continue;
            if (!mach_tracked(f, p)) continue;
            if (S->open.p[p] >= 0) {
                mach_fail(f, "linscan: live physical register clobbered");
                return;
            }
            ls_segment(S, p, 2 * i + 1, 2 * i + 1);
        }
        int32_t nuses = mach_nuses(x);
        for (int32_t k = 0; k < nuses; k++) {
            int32_t r = mach_use(f, x, k);
            if (mach_tracked(f, r)) ls_use(S, r, 2 * i);
        }
    }
    for (int32_t r = 0; r < nregs; r++) {
        if (((in[r >> 6] >> (r & 63)) & 1) == 0) continue;
        if (r >= S->nphys) {
            ls_extend(S, r, 2 * first);
            continue;
        }
        if (first != 0) {
            mach_fail(f, "linscan: physical register live into a block");
            return;
        }
        ls_segment(S, r, 0, S->open.p[r]);
        S->open.p[r] = -1;
    }
    for (int32_t p = 0; p < S->nphys; p++) {
        if (S->open.p[p] >= 0) {
            mach_fail(f, "linscan: physical register used before set");
            return;
        }
    }
}

static void ls_hints(Ls *S) {
    MachFun *f = S->f;
    for (size_t i = 0; i < f->ins.n; i++) {
        const MachIns *x = &f->ins.p[i];
        if (x->op != MACH_MOVE) continue;
        int32_t src = x->arg[0];
        int32_t dst = x->res;
        if (dst >= S->nphys && S->hint.p[dst] < 0) S->hint.p[dst] = src;
        if (src >= S->nphys && dst < S->nphys && S->hint.p[src] < 0) {
            S->hint.p[src] = dst;
        }
    }
}

static bool ls_fixed(Ls *S, int32_t p, const LsInterval *I) {
    int32_t end = S->seg_first.p[p + 1];
    int32_t c = S->cursor.p[p];
    while (c < end && S->segs.p[c].hi < I->lo) c++;
    S->cursor.p[p] = c;
    return c < end && S->segs.p[c].lo <= I->hi;
}

static bool ls_free(Ls *S, int32_t p, const LsInterval *I, uint8_t cls) {
    const MachTarget *t = S->f->target;
    if (p < 0 || p >= S->nphys) return false;
    if (t->cls[p] != cls || ((t->allocatable >> p) & 1) == 0) return false;
    if (S->holder.p[p] >= 0) return false;
    return !ls_fixed(S, p, I);
}

static void ls_take(Ls *S, int32_t p, int32_t k) {
    MachFun *f = S->f;
    S->holder.p[p] = k;
    f->regs.p[S->ints.p[k].reg].loc = p;
    if ((f->target->callee_saved >> p) & 1) f->used_callee |= (uint64_t)1 << p;
}

static void ls_spill(Ls *S, int32_t reg) {
    S->f->regs.p[reg].loc = -(S->f->nslots + 2);
    S->f->nslots++;
}

static void ls_alloc(Ls *S, int32_t k) {
    MachFun *f = S->f;
    const MachTarget *t = f->target;
    const LsInterval *I = &S->ints.p[k];
    uint8_t cls = f->regs.p[I->reg].cls;
    for (int32_t p = 0; p < S->nphys; p++) {
        int32_t h = S->holder.p[p];
        if (h >= 0 && S->ints.p[h].hi < I->lo) S->holder.p[p] = -1;
    }
    int32_t h = S->hint.p[I->reg];
    if (h >= S->nphys) h = f->regs.p[h].loc;
    if (ls_free(S, h, I, cls)) {
        ls_take(S, h, k);
        return;
    }
    for (int32_t j = 0; j < t->norder[cls]; j++) {
        int32_t p = t->order[cls][j];
        if (ls_free(S, p, I, cls)) {
            ls_take(S, p, k);
            return;
        }
    }
    int32_t best = -1;
    for (int32_t j = 0; j < t->norder[cls]; j++) {
        int32_t p = t->order[cls][j];
        if (S->holder.p[p] < 0 || ls_fixed(S, p, I)) continue;
        if (best < 0 || S->ints.p[S->holder.p[p]].hi
                > S->ints.p[S->holder.p[best]].hi) {
            best = p;
        }
    }
    if (best >= 0 && S->ints.p[S->holder.p[best]].hi > I->hi) {
        ls_spill(S, S->ints.p[S->holder.p[best]].reg);
        ls_take(S, best, k);
        return;
    }
    ls_spill(S, I->reg);
}

bool mach_linscan(MachFun *f, const MachLive *L) {
    Allocator &al = *f->al;
    Ls S;
    S.f = f;
    S.nphys = f->target->nphys;
    int32_t nregs = (int32_t)f->regs.n;
    S.lo.reserve(al, nregs);
    S.hi.reserve(al, nregs);
    S.hint.reserve(al, nregs);
    for (int32_t r = 0; r < nregs; r++) {
        S.lo.push_back(al, INT32_MAX);
        S.hi.push_back(al, -1);
        S.hint.push_back(al, -1);
    }
    S.open.reserve(al, S.nphys);
    S.holder.reserve(al, S.nphys);
    S.cursor.reserve(al, S.nphys);
    S.seg_first.reserve(al, (size_t)S.nphys + 1);
    for (int32_t p = 0; p < S.nphys; p++) {
        S.open.push_back(al, -1);
        S.holder.push_back(al, -1);
        S.cursor.push_back(al, 0);
    }
    S.segs.reserve(al, 64);
    for (int32_t b = 0; b < L->nblocks && f->err == nullptr; b++) {
        ls_block(&S, L, b);
    }
    if (f->err != nullptr) return false;

    qsort(S.segs.p, S.segs.n, sizeof(LsSegment), ls_cmp_segment);
    size_t c = 0;
    for (int32_t p = 0; p <= S.nphys; p++) {
        while (c < S.segs.n && S.segs.p[c].reg < p) c++;
        S.seg_first.push_back(al, (int32_t)c);
    }
    for (int32_t p = 0; p < S.nphys; p++) S.cursor.p[p] = S.seg_first.p[p];

    S.ints.reserve(al, (size_t)nregs);
    for (int32_t r = S.nphys; r < nregs; r++) {
        if (S.hi.p[r] < 0) continue;
        LsInterval I;
        I.reg = r;
        I.lo = S.lo.p[r];
        I.hi = S.hi.p[r];
        S.ints.push_back(al, I);
    }
    qsort(S.ints.p, S.ints.n, sizeof(LsInterval), ls_cmp_interval);
    ls_hints(&S);
    for (size_t k = 0; k < S.ints.n; k++) ls_alloc(&S, (int32_t)k);
    return f->err == nullptr;
}

}
