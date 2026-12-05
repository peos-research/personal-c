/* floor, ceil, trunc, round, rint, nearbyint, copysign, fmin, fmax,
   fma, lrint, llrint and the float forms, and __builtin_popcount,
   parity, clz, ctz, ffs made instructions (peccgen.c's math_call): the
   values of the C library (gcc's calls) for -0.0, NaN, infinities, ties,
   the largest double below 0.5, whole numbers past 2^52; constants
   folded; the functions still there through a pointer */
#include <math.h>
#include <stdio.h>
#include <string.h>

static double vd(double x) { volatile double v = x; return v; }
static float vf(float x) { volatile float v = x; return v; }
static unsigned vu(unsigned x) { volatile unsigned v = x; return v; }
static unsigned long long vq(unsigned long long x) { volatile unsigned long long v = x; return v; }
static int vi(int x) { volatile int v = x; return v; }

static void show(const char *what, double x)
{
    if (x != x)
        printf("%s nan%s\n", what, signbit(x) ? " (neg)" : "");
    else
        printf("%s %a%s\n", what, x, signbit(x) ? " (neg)" : "");
}

static const double ds[] = { 0.0, -0.0, 0.5, -0.5, 1.5, -1.5, 2.5, -2.5, 0.49999999999999994,
                             -0.49999999999999994, 2.4999999999999996, 3.7, -3.7, 4503599627370497.0,
                             -4503599627370497.0, 9007199254740993.0, 1e300, -1e300, 4.9e-324 };
static const float fs[] = { 0.0f, -0.0f, 0.5f, -0.5f, 1.5f, -1.5f, 2.5f, -2.5f, 0.49999997f,
                            3.7f, -3.7f, 8388609.0f, -8388609.0f, 1e30f, 1.4e-45f };

int main(void)
{
    double inf = 1.0 / vd(0.0), nan = vd(0.0) / vd(0.0);
    char name[64];
    unsigned i;

    for (i = 0; i < sizeof ds / sizeof *ds; i++) {
        double x = vd(ds[i]);
        snprintf(name, sizeof name, "%a", ds[i]);
        printf("%s:", name);
        show(" floor", floor(x));
        show("  ceil", ceil(x));
        show("  trunc", trunc(x));
        show("  round", round(x));
        show("  rint", rint(x));
        show("  nearbyint", nearbyint(x));
        if (fabs(x) < 1e18)
            printf("  lrint %ld llrint %lld\n", lrint(x), llrint(x));
    }
    for (i = 0; i < sizeof fs / sizeof *fs; i++) {
        float x = vf(fs[i]);
        snprintf(name, sizeof name, "%a", (double)fs[i]);
        printf("%sf:", name);
        show(" floorf", floorf(x));
        show("  ceilf", ceilf(x));
        show("  truncf", truncf(x));
        show("  roundf", roundf(x));
        show("  rintf", rintf(x));
        show("  nearbyintf", nearbyintf(x));
        if (fabsf(x) < 1e18f)
            printf("  lrintf %ld llrintf %lld\n", lrintf(x), llrintf(x));
    }
    show("floor(inf)", floor(inf));
    show("round(-inf)", round(-inf));
    show("trunc(nan)", trunc(nan));
    show("roundf(nan)", roundf((float)nan));

    show("copysign(3, -0)", copysign(vd(3.0), vd(-0.0)));
    show("copysign(-3, 1)", copysign(vd(-3.0), vd(1.0)));
    show("copysign(nan, -1)", copysign(nan, vd(-1.0)));
    show("copysignf(2, -inf)", copysignf(vf(2.0f), (float)-inf));
    show("fmin(1, 2)", fmin(vd(1.0), vd(2.0)));
    show("fmin(nan, 2)", fmin(nan, vd(2.0)));
    show("fmin(2, nan)", fmin(vd(2.0), nan));
    show("fmax(-1, -2)", fmax(vd(-1.0), vd(-2.0)));
    show("fmax(nan, -2)", fmax(nan, vd(-2.0)));
    show("fmax(-2, nan)", fmax(vd(-2.0), nan));
    show("fminf(3, nan)", fminf(vf(3.0f), (float)nan));
    show("fmaxf(3, 4)", fmaxf(vf(3.0f), vf(4.0f)));
    show("fminf(-inf, 0)", fminf((float)-inf, vf(0.0f)));
    /* one rounding: 0.1 * 10 - 1 is 2^-54 exactly, as a fused multiply-add */
    show("fma(0.1, 10, -1)", fma(vd(0.1), vd(10.0), vd(-1.0)));
    show("fma(1e308, 10, -inf)", fma(vd(1e308), vd(10.0), -inf));
    show("fmaf(0.1, 10, -1)", fmaf(vf(0.1f), vf(10.0f), vf(-1.0f)));
    show("fma(2, 3, 4) folded", fma(2.0, 3.0, 4.0));
    show("floor(-2.5) folded", floor(-2.5));
    show("round(2.5) folded", round(2.5));
    show("fmin(nan, 1) folded", fmin(NAN, 1.0));
    printf("lrint(2.5) folded %ld\n", lrint(2.5));

    printf("popcount %d %d %d %d\n", __builtin_popcount(vu(0)), __builtin_popcount(vu(0xf0f0u)),
           __builtin_popcountl(vq(~0ull)), __builtin_popcountll(vq(0x8000000000000001ull)));
    printf("parity %d %d %d\n", __builtin_parity(vu(7)), __builtin_parity(vu(6)),
           __builtin_parityll(vq(0x8000000000000001ull)));
    printf("clz %d %d %d %d\n", __builtin_clz(vu(1)), __builtin_clz(vu(0x80000000u)),
           __builtin_clzl(vq(1)), __builtin_clzll(vq(0x0000010000000000ull)));
    printf("ctz %d %d %d %d\n", __builtin_ctz(vu(1)), __builtin_ctz(vu(0x80000000u)),
           __builtin_ctzl(vq(0x8000000000000000ull)), __builtin_ctzll(vq(0x0000010000000000ull)));
    printf("ffs %d %d %d %d %d\n", __builtin_ffs(vi(0)), __builtin_ffs(vi(1)), __builtin_ffs(vi(-2)),
           __builtin_ffsl((long)vq(0x8000000000000000ull)), __builtin_ffsll((long long)vq(0)));
    printf("folded %d %d %d %d %d\n", __builtin_popcount(0xffu), __builtin_clz(1u), __builtin_ctzll(256ull),
           __builtin_ffs(0), __builtin_parity(3u));
    /* in expressions, mixed with comparisons */
    printf("expr %d\n", (vi(3) < vi(4)) + __builtin_popcount(vu(7)) * 2 + (vi(1) == vi(2)));

    /* the functions themselves */
    double (*f)(double) = floor;
    show("through a pointer", f(vd(-1.5)));
    show("(round)(-0.5)", (round)(vd(-0.5)));
    show("__builtin_floor(1.5)", __builtin_floor(vd(1.5)));
    show("__builtin_copysign(1, -1)", __builtin_copysign(vd(1.0), vd(-1.0)));
    return 0;
}
