#include <math.h>
#include <stdint.h>
#include <stdio.h>

int64_t t_add(int64_t a, int64_t b);
int64_t t_fact(int64_t n);
int64_t t_fib(int64_t n);
int64_t t_sum(const int32_t *a, int64_t n);
double t_dot(const double *x, const double *y, int64_t n);
void t_saxpy(int64_t n, float a, const float *x, float *y);
int64_t t_divmod(int64_t a, int64_t b);
int64_t t_shift(int64_t a, int64_t s);
int64_t t_cmp(int64_t a, int64_t b);
int64_t t_fcmp(double x, double y);
double t_math(double x);
int64_t t_print(int64_t i, double x);
double t_many(int64_t i0, double x0, int64_t i1, double x1, int64_t i2,
    double x2, int64_t i3, double x3, int64_t i4, double x4, int64_t i5,
    double x5, int64_t i6, double x6, int64_t i7, double x7, int64_t i8,
    double x8, int64_t i9, double x9);
double t_callmany(int64_t base);
double t_spill(int64_t a, double x);
int64_t t_ext(int64_t a);
int64_t t_conv(int64_t i, double x, float y);
float t_neg(float x);
double t_global(void);
int64_t t_big(int64_t a);
int64_t t_loop(int64_t n);
double t_slot(int64_t a, double x);

extern int64_t t_counter;

static int failed = 0;

static void check(const char *name, int ok) {
    if (!ok) {
        printf("FAIL %s\n", name);
        failed++;
    }
}

int c_many(int64_t a0, int64_t a1, int64_t a2, int64_t a3, int64_t a4,
        int64_t a5, int64_t a6, int64_t a7, int64_t a8, int64_t a9) {
    return (int)(a0 + 2 * a1 + 3 * a2 + 4 * a3 + 5 * a4 + 6 * a5 + 7 * a6
        + 8 * a7 + 9 * a8 + 10 * a9);
}

double c_slots(const int64_t *arr, const int64_t *pick, double *x) {
    double r = (double)(arr[0] + arr[1] + arr[2] + arr[3] + 100 * *pick);
    if (((uintptr_t)x & 15) != 0) r = -1.0;
    r += *x;
    *x = 0.25;
    return r;
}

int64_t c_twice(int64_t a) {
    return 2 * a;
}

static int64_t loop_ref(int64_t n) {
    uint64_t acc[20];
    uint64_t s = 0;
    for (int k = 0; k < 20; k++) acc[k] = (uint64_t)k;
    for (int64_t i = 0; i < n; i++) {
        for (int k = 0; k < 20; k++) {
            acc[k] += (uint64_t)c_twice(i + k) ^ (acc[(k + 7) % 20] * 3);
        }
    }
    for (int k = 0; k < 20; k++) s += acc[k] * (uint64_t)(k + 1);
    return (int64_t)s;
}

static int64_t fcmp_ref(double x, double y) {
    int64_t r = 0;
    int c[6];
    c[0] = x == y;
    c[1] = x != y;
    c[2] = x < y;
    c[3] = x <= y;
    c[4] = x > y;
    c[5] = x >= y;
    for (int k = 0; k < 6; k++) {
        if (c[k]) r |= ((int64_t)1 << k) | ((int64_t)64 << k);
    }
    return r;
}

static int64_t cmp_ref(int64_t a, int64_t b) {
    return (a < b) | ((a == b) << 1) | (((uint64_t)a < (uint64_t)b) << 2)
        | ((5 < a) << 3);
}

static int64_t shift_ref(int64_t a, int64_t s) {
    int64_t x = (int64_t)((uint64_t)a << s) ^ (int64_t)((uint64_t)a >> 3);
    return x - (((a >> s) & 255) | 256);
}

static double spill_ref(int64_t a, double x) {
    int64_t iv[24];
    double fv[24];
    for (int k = 0; k < 24; k++) {
        iv[k] = a * (k + 1);
        fv[k] = x * (k + 1.0);
    }
    double s = sqrt(x);
    int64_t t = 0;
    for (int k = 0; k < 24; k++) {
        t += iv[k] ^ iv[23 - k];
        s += fv[k] / fv[23 - k];
    }
    t = t % iv[6];
    t = (int64_t)((uint64_t)t << (iv[2] & 3));
    return s + (double)t;
}

int main(void) {
    static const int32_t ia[5] = { 3, -4, 5, 100000, -7 };
    static const double dx[4] = { 1.0, 2.0, 3.0, 4.5 };
    static const double dy[4] = { -1.0, 0.5, 2.0, 2.0 };
    static const float sx[5] = { 1.0f, 2.0f, 3.0f, 4.0f, 5.0f };
    float sy[5] = { 0.5f, 0.25f, -1.0f, 8.0f, 0.0f };
    static const double pairs[5][2] = {
        { 1.0, 2.0 }, { 2.0, 1.0 }, { 3.0, 3.0 }, { NAN, 1.0 }, { 1.0, NAN }
    };

    check("add", t_add(40, 2) == 42);
    check("fact", t_fact(10) == 3628800 && t_fact(0) == 1);
    check("fib", t_fib(20) == 6765);
    check("sum", t_sum(ia, 5) == 99997);
    check("dot", t_dot(dx, dy, 4) == 15.0);
    t_saxpy(5, 2.0f, sx, sy);
    check("saxpy", sy[0] == 2.5f && sy[1] == 4.25f && sy[2] == 5.0f
        && sy[3] == 16.0f && sy[4] == 10.0f);
    check("divmod", t_divmod(47, 5) == 9002 && t_divmod(-47, 5) == -9002);
    check("shift", t_shift(0x1234567, 5) == shift_ref(0x1234567, 5)
        && t_shift(-99, 2) == shift_ref(-99, 2));
    check("cmp", t_cmp(1, 2) == cmp_ref(1, 2) && t_cmp(7, 7) == cmp_ref(7, 7)
        && t_cmp(-1, 3) == cmp_ref(-1, 3) && t_cmp(9, -4) == cmp_ref(9, -4));
    for (int k = 0; k < 5; k++) {
        check("fcmp", t_fcmp(pairs[k][0], pairs[k][1])
            == fcmp_ref(pairs[k][0], pairs[k][1]));
    }
    check("math", t_math(9.0) == 84.0);
    check("print", t_print(42, 1.5) == 25);
    check("many", t_many(1, 0.5, 2, 1.0, 3, 1.5, 4, 2.0, 5, 2.5, 6, 3.0, 7, 3.5,
        8, 4.0, 9, 4.5, 10, 5.0) == 1512.5);
    {
        double want = 0.0;
        int64_t args[10];
        for (int k = 0; k < 10; k++) {
            want += (double)((100 + k) * (k + 1)) * (0.5 * (k + 1));
            args[k] = 100 - k;
        }
        want += c_many(args[0], args[1], args[2], args[3], args[4], args[5],
            args[6], args[7], args[8], args[9]);
        check("callmany", t_callmany(100) == want);
    }
    check("spill", t_spill(37, 2.25) == spill_ref(37, 2.25));
    check("ext", t_ext(0x1234589f1) == (int64_t)(int8_t)0xf1 + 0x89f1
        + ((int64_t)(int32_t)0x234589f1 ^ (int64_t)0x234589f1));
    check("ext2", t_ext(0x9f000080) == (int64_t)(int8_t)0x80 + 0x0080
        + ((int64_t)(int32_t)0x9f000080 ^ (int64_t)0x9f000080));
    check("conv", t_conv(7, 2.5, 0.75f) == 5);
    check("neg", t_neg(3.5f) == -3.5f && t_neg(-2.0f) == -2.0f);
    check("global", t_global() == 2.5 + 1.5 + (42 - 7 + 300 - 2 + 9)
        && t_counter == 42);
    check("big", t_big(1) == (1 ^ 0x123456789abcdef0LL) - 5000000000LL);

    check("loop", t_loop(9) == loop_ref(9) && t_loop(0) == loop_ref(0));

    check("slot", t_slot(5, 1.5) == 70.0 + 100 * 20 + 1.5 + 0.25);

    if (failed == 0) printf("native: all checks passed\n");
    return failed != 0;
}
