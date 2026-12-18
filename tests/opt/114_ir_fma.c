/* fma and fmaf with negated operands: fma(a, b, -c), fma(-a, b, c),
   fma(-a, b, -c), fma(a, -b, c) and the float forms, one vfmsub, vfnmadd,
   vfnmsub at x86-64-v3 (x86_64-ir.c's ir_fma_neg: the front's xor of the
   sign taken into the FMA's form), a libm call below; a negation whose
   value is read again besides the FMA; fmaf's result moved between
   registers (movaps, not movss, in the front: one instruction). Over
   signed zeros, infinities, NaNs, and products whose rounding the fused
   operation keeps. NaNs print as nan (their sign is libm's below v3). The
   expected output is gcc's. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NI __attribute__((noinline)) static

NI double f_fma(double a, double b, double c) { return fma(a, b, c); }
NI double f_fms(double a, double b, double c) { return fma(a, b, -c); }
NI double f_fnma(double a, double b, double c) { return fma(-a, b, c); }
NI double f_fnmb(double a, double b, double c) { return fma(a, -b, c); }
NI double f_fnms(double a, double b, double c) { return fma(-a, b, -c); }
NI double f_twice(double a, double b, double c) { return fma(a, b, -c) * -c; }
NI float g_fma(float a, float b, float c) { return fmaf(a, b, c); }
NI float g_fms(float a, float b, float c) { return fmaf(a, b, -c); }
NI float g_fnma(float a, float b, float c) { return fmaf(-a, b, c); }
NI float g_fnms(float a, float b, float c) { return fmaf(-a, b, -c); }

static void pd(double x)
{
    unsigned long long u;
    memcpy(&u, &x, 8);
    if (x != x)
        printf(" nan");
    else
        printf(" %016llx", u);
}

static void pf(float x)
{
    unsigned u;
    memcpy(&u, &x, 4);
    if (x != x)
        printf(" nan");
    else
        printf(" %08x", u);
}

int main(void)
{
    static const double dv[] = { 0.0, -0.0, 1.0, -1.5, 1.0 + 0x1p-30, 1.0 - 0x1p-30, 3.0e300,
                                 INFINITY, -INFINITY, NAN, 0x1p-1074 };
    static const float fv[] = { 0.0f, -0.0f, 1.0f, -1.5f, 1.0f + 0x1p-12f, 1.0f - 0x1p-12f, 3.0e38f,
                                INFINITY, -INFINITY, NAN, 0x1p-149f };
    int n = sizeof dv / sizeof *dv, i, j, k;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) {
            printf("%d %d:", i, j);
            for (k = 0; k < n; k += 2) {
                double a = dv[i], b = dv[j], c = dv[k];
                if (k == 4)
                    c = -1.0;
                pd(f_fma(a, b, c)), pd(f_fms(a, b, c)), pd(f_fnma(a, b, c)), pd(f_fnmb(a, b, c));
                pd(f_fnms(a, b, c)), pd(f_twice(a, b, c));
                pf(g_fma(fv[i], fv[j], k == 4 ? -1.0f : fv[k])), pf(g_fms(fv[i], fv[j], k == 4 ? -1.0f : fv[k]));
                pf(g_fnma(fv[i], fv[j], fv[k])), pf(g_fnms(fv[i], fv[j], fv[k]));
            }
            printf("\n");
        }
    return 0;
}
