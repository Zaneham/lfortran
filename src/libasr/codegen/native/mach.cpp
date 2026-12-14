#include <cstdio>
#include <cstring>

#include <libasr/codegen/native/mach.h>

namespace LCompilers {

MachFun *mach_fun(Allocator &al, const MachTarget *target, const char *name,
        bool global) {
    MachFun *f = al.allocate<MachFun>(1);
    f->al = &al;
    f->target = target;
    f->name = name;
    f->global = global;
    f->has_call = false;
    f->nlabels = 0;
    f->nslots = 0;
    f->outgoing = 0;
    f->locals = 0;
    f->used_callee = 0;
    f->regs.reserve(al, 64);
    f->ins.reserve(al, 64);
    f->ext.reserve(al, 16);
    f->err = nullptr;
    for (int32_t p = 0; p < target->nphys; p++) {
        MachReg r;
        r.cls = target->cls[p];
        r.ty = r.cls == MACH_CLS_INT ? CMM_INT : CMM_F64;
        r.loc = p;
        f->regs.push_back(al, r);
    }
    return f;
}

void mach_fail(MachFun *f, const char *msg) {
    if (f->err == nullptr) f->err = msg;
}

int32_t mach_newreg(MachFun *f, uint8_t ty) {
    MachReg r;
    r.cls = ty == CMM_INT ? MACH_CLS_INT : MACH_CLS_FLT;
    r.ty = ty;
    r.loc = MACH_NOLOC;
    f->regs.push_back(*f->al, r);
    return (int32_t)f->regs.n - 1;
}

int32_t mach_newlabel(MachFun *f) {
    return f->nlabels++;
}

MachIns *mach_push(MachFun *f, uint8_t op) {
    MachIns x;
    memset(&x, 0, sizeof(x));
    x.op = op;
    x.scale = 1;
    x.res = -1;
    x.arg[0] = -1;
    x.arg[1] = -1;
    x.arg[2] = -1;
    x.label = -1;
    f->ins.push_back(*f->al, x);
    return &f->ins.p[f->ins.n - 1];
}

void mach_prune(MachFun *f) {
    size_t n = f->ins.n;
    size_t w = 0;
    bool dead = false;
    for (size_t i = 0; i < n; i++) {
        MachIns x = f->ins.p[i];
        if (x.op == MACH_LABEL) dead = false;
        if (dead) continue;
        if (x.op == MACH_JMP || x.op == MACH_RET || x.op == MACH_TRAP) dead = true;
        f->ins.p[w++] = x;
    }
    n = w;
    w = 0;
    for (size_t i = 0; i < n; i++) {
        MachIns x = f->ins.p[i];
        bool next = false;
        for (size_t j = i + 1; x.op == MACH_JMP && j < n
                && f->ins.p[j].op == MACH_LABEL; j++) {
            if (f->ins.p[j].label == x.label) next = true;
        }
        if (!next) f->ins.p[w++] = x;
    }
    f->ins.n = w;
}

int32_t mach_nuses(const MachIns *x) {
    return 3 + x->ext_n;
}

int32_t mach_use(const MachFun *f, const MachIns *x, int32_t k) {
    if (k < 3) return x->arg[k];
    return f->ext.p[x->ext_lo + k - 3];
}

bool mach_tracked(const MachFun *f, int32_t reg) {
    if (reg < 0) return false;
    if (reg >= f->target->nphys) return true;
    return ((f->target->allocatable >> reg) & 1) != 0;
}

int32_t mach_slot(int32_t loc) {
    return -(loc + 2);
}

static const char *mach_op_name(uint8_t op) {
    static const char *names[] = {
        "move", "const_int", "const_flt", "const_sym", "frameaddr", "load",
        "loadarg",
        "store", "add", "sub", "mul", "and", "or", "xor", "shl", "shr", "sar",
        "cqo", "idiv", "cmpset", "cmpbr", "sext", "zext", "negf", "absf",
        "addf", "subf", "mulf", "divf", "fcmpset", "fcmpbr", "fltofint",
        "intofflt", "fltconv", "call", "callind", "label", "jmp", "ret", "trap"
    };
    return op <= MACH_TRAP ? names[op] : "?";
}

static void mach_print_reg(const MachFun *f, int32_t r, std::string &out) {
    char buf[48];
    int32_t loc = f->regs.p[r].loc;
    if (r < f->target->nphys) {
        snprintf(buf, sizeof(buf), "p%d", r);
    } else if (loc == MACH_NOLOC) {
        snprintf(buf, sizeof(buf), "v%d", r);
    } else if (loc >= 0) {
        snprintf(buf, sizeof(buf), "v%d[p%d]", r, loc);
    } else {
        snprintf(buf, sizeof(buf), "v%d[s%d]", r, mach_slot(loc));
    }
    out += buf;
}

void mach_print(const MachFun *f, std::string &out) {
    char buf[64];
    out += f->name;
    out += ":\n";
    for (size_t i = 0; i < f->ins.n; i++) {
        const MachIns *x = &f->ins.p[i];
        if (x->op == MACH_LABEL) {
            snprintf(buf, sizeof(buf), "L%d:\n", x->label);
            out += buf;
            continue;
        }
        out += "  ";
        if (x->res >= 0) {
            mach_print_reg(f, x->res, out);
            out += " = ";
        }
        out += mach_op_name(x->op);
        int32_t nuses = mach_nuses(x);
        for (int32_t k = 0; k < nuses; k++) {
            int32_t r = mach_use(f, x, k);
            if (r < 0) continue;
            out += " ";
            mach_print_reg(f, r, out);
        }
        if (x->flags & MACH_IMM || x->op == MACH_CONST_INT) {
            snprintf(buf, sizeof(buf), " $%lld", (long long)x->imm);
            out += buf;
        }
        if (x->op == MACH_CONST_FLT) {
            snprintf(buf, sizeof(buf), " %.17g", x->f);
            out += buf;
        }
        if (x->sym != nullptr) {
            out += " ";
            out += x->sym;
        }
        if (x->op == MACH_LOAD || x->op == MACH_STORE) {
            snprintf(buf, sizeof(buf), " disp=%d scale=%d", x->disp, x->scale);
            out += buf;
        }
        if (x->label >= 0) {
            snprintf(buf, sizeof(buf), " L%d", x->label);
            out += buf;
        }
        out += "\n";
    }
}

}
