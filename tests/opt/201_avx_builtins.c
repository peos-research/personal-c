/* AVX's builtins of 32-byte vectors in a function that has AVX and not AVX2,
   where the program's vectors of that size are in memory: they gave their
   first operand back, or ended the compiler (three operands). */
#include <stdio.h>
#include <string.h>

typedef float f16 __attribute__((vector_size(16)));
typedef float f32 __attribute__((vector_size(32)));
typedef double g16 __attribute__((vector_size(16)));
typedef double g32 __attribute__((vector_size(32)));
typedef float f32_ __attribute__((vector_size(32), may_alias, aligned(4)));

static int bad;
static float a[8] = { 1, -2, 3, -4, 5, -6, 7, -8 }, b[8] = { 9, 10, -11, 12, 13, -14, 15, 16 };
static double p[4] = { 1.5, -2, 3, -4 }, q[4] = { 1, 2, 3, 4 };

static __attribute__((noinline)) void is(const char *what, const float *r, float x0, float x1, float x2, float x3,
                                         float x4, float x5, float x6, float x7)
{
    float x[8] = { x0, x1, x2, x3, x4, x5, x6, x7 };
    for (int i = 0; i < 8; i++)
        if (r[i] != x[i])
            printf("%s: element %d is %g, not %g\n", what, i, r[i], x[i]), bad++;
}

static __attribute__((noinline)) void isd(const char *what, const double *r, double x0, double x1, double x2, double x3)
{
    double x[4] = { x0, x1, x2, x3 };
    for (int i = 0; i < 4; i++)
        if (r[i] != x[i])
            printf("%s: element %d is %g, not %g\n", what, i, r[i], x[i]), bad++;
}

__attribute__((noinline, target("avx"))) void two(const f32 *x, const f32 *y, f32 *r)
{
    f32 v = *x, w = *y;
    r[0] = __builtin_ia32_blendps256(v, w, 0x5a);
    r[1] = __builtin_ia32_vinsertf128_ps256(v, *(const f16 *)y, 1);
    r[2] = __builtin_ia32_maxps256(-v, __builtin_ia32_minps256(v, w));
    r[3] = __builtin_ia32_haddps256(v + w, v);
    r[4] = __builtin_ia32_vperm2f128_ps256(v, w, 0x21);
}

__attribute__((noinline, target("avx"))) void three(const f32 *x, const f32 *y, f32 *r)
{
    r[0] = __builtin_ia32_blendvps256(-*x, *y, *x);
    r[1] = __builtin_ia32_blendvps256(*x, __builtin_ia32_blendvps256(*y, *x, *y), __builtin_ia32_addsubps256(*x, *y));
}

__attribute__((noinline, target("avx"))) int doubles(const g32 *x, const g32 *y, g32 *r)
{
    g32 v = *x, less = __builtin_ia32_cmppd256(v, *y, 1);
    g16 high = (g16)__builtin_ia32_vextractf128_ps256((f32)v, 1);
    r[0] = __builtin_ia32_andpd256(less, *y);
    r[1] = __builtin_ia32_sqrtpd256(*y * *y);
    r[2] = (g32)__builtin_ia32_vinsertf128_ps256((f32)v, (f16)high, 0);
    return __builtin_ia32_movmskpd256(less) * 10 + __builtin_ia32_vtestzpd256(less, v);
}

__attribute__((noinline, target("avx"))) float loop(const float *x, int n)
{
    f32 sum = { 0 };
    f16 low, high;
    for (int i = 0; i < n; i++)
        sum = __builtin_ia32_maxps256(sum, *(const f32_ *)(x + i));
    low = __builtin_ia32_vextractf128_ps256(sum, 0), high = __builtin_ia32_vextractf128_ps256(sum, 1);
    return low[0] + low[1] * 100 + high[3] * 10000;
}

int main(void)
{
    f32 x, y, r[5];
    g32 v, w, d[3];
    memcpy(&x, a, 32), memcpy(&y, b, 32), memcpy(&v, p, 32), memcpy(&w, q, 32);
    two(&x, &y, r);
    is("blendps256", (float *)&r[0], 1, 10, 3, 12, 13, -6, 15, -8);
    is("vinsertf128", (float *)&r[1], 1, -2, 3, -4, 9, 10, -11, 12);
    is("maxps256", (float *)&r[2], 1, 2, -3, 4, 5, 6, 7, 8);
    is("haddps256", (float *)&r[3], 18, 0, -1, -1, -2, 30, -1, -1);
    is("vperm2f128", (float *)&r[4], 5, -6, 7, -8, 9, 10, -11, 12);
    three(&x, &y, r);
    is("blendvps256", (float *)&r[0], -1, 10, -3, 12, -5, -14, -7, 16);
    is("nested", (float *)&r[1], 9, -2, 3, -4, 13, -6, 15, -8);
    int m = doubles(&v, &w, d);
    isd("andpd256", (double *)&d[0], 0, 2, 0, 4);
    isd("sqrtpd256", (double *)&d[1], 1, 2, 3, 4);
    isd("vinsertf128_pd256", (double *)&d[2], 3, -4, 3, -4);
    if (m != 100)
        printf("movmskpd256, vtestzpd256: %d\n", m), bad++;
    float t[12] = { 1, 2, 3, 0, 1, 2, 3, 4, 5, 6, 7, 8 };
    if (loop(t, 5) != 3 + 300 + 80000)
        printf("loop: %g\n", loop(t, 5)), bad++;
    printf("%d wrong\n", bad);
    return 0;
}
