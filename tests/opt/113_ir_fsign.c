/* A floating value's sign: -x, -(a * b), fabs and copysign of doubles and
   floats, as one xor, and or and/or of the sign bit in xmm registers
   (the front's xorps of a .rodata sign; x86_64-ir.c's xs_fbit at -O2),
   over signed zeros, infinities, NaNs of either sign and with a payload,
   subnormals and the largest values; a negation whose value is read
   twice, one read in a loop, and a negation in a vector function. The
   results are printed as their bits (a NaN's sign shows). The expected
   output is gcc's. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#define NI __attribute__((noinline)) static

NI double neg(double x) { return -x; }
NI float negf(float x) { return -x; }
NI double nmul(double a, double b) { return -(a * b); }
NI float nmulf(float a, float b) { return -(a * b); }
NI double fab(double x) { return fabs(x); }
NI float fabf(float x) { return fabsf(x); }
NI double cps(double x, double y) { return copysign(x, y); }
NI float cpsf(float x, float y) { return copysignf(x, y); }
NI double negabs(double x) { return -fabs(x); }
NI double twice(double x) { double n = -x; return n * x + n; }
NI double negsum(const double *a, int n)
{
    double s = 0;
    for (int i = 0; i < n; i++)
        s += -a[i] * 2.0;
    return s;
}
NI void negall(double *a, int n)
{
    for (int i = 0; i < n; i++)
        a[i] = -a[i];
}

static unsigned long long bd(double x) { unsigned long long u; memcpy(&u, &x, 8); return u; }
static unsigned bf(float x) { unsigned u; memcpy(&u, &x, 4); return u; }
static double db(unsigned long long u) { double x; memcpy(&x, &u, 8); return x; }
static float fb(unsigned u) { float x; memcpy(&x, &u, 4); return x; }

int main(void)
{
    static const unsigned long long dv[] = {
        0, 0x8000000000000000ull, 0x3ff8000000000000ull, 0xbff8000000000000ull,
        0x7ff0000000000000ull, 0xfff0000000000000ull, 0x7ff8000000000000ull,
        0xfff8000000000123ull, 0x7ff4000000000001ull, 0x0000000000000001ull,
        0x800fffffffffffffull, 0x7fefffffffffffffull, 0xc009219ff2b2d4a1ull };
    static const unsigned fv[] = {
        0, 0x80000000u, 0x3fc00000u, 0xbfc00000u, 0x7f800000u, 0xff800000u,
        0x7fc00000u, 0xffc00123u, 0x7fa00001u, 0x00000001u, 0x807fffffu, 0x7f7fffffu };
    int nd = sizeof dv / sizeof *dv, nf = sizeof fv / sizeof *fv, i, j;
    double a[8];
    for (i = 0; i < nd; i++) {
        double x = db(dv[i]);
        printf("d %016llx: %016llx %016llx %016llx %016llx\n", dv[i], bd(neg(x)), bd(fab(x)),
               bd(negabs(x)), bd(nmul(x, 1.0)));
        for (j = 0; j < nd; j += 3)
            printf("  cps %016llx nmul %016llx\n", bd(cps(x, db(dv[j]))), bd(nmul(x, db(dv[j]))));
    }
    for (i = 0; i < nf; i++) {
        float x = fb(fv[i]);
        printf("f %08x: %08x %08x %08x\n", fv[i], bf(negf(x)), bf(fabf(x)), bf(nmulf(x, 1.0f)));
        for (j = 0; j < nf; j += 3)
            printf("  cpsf %08x nmulf %08x\n", bf(cpsf(x, fb(fv[j]))), bf(nmulf(x, fb(fv[j]))));
    }
    printf("twice %016llx %016llx\n", bd(twice(1.5)), bd(twice(-0.0)));
    for (i = 0; i < 8; i++)
        a[i] = i - 3.5;
    printf("negsum %016llx\n", bd(negsum(a, 8)));
    negall(a, 8);
    for (i = 0; i < 8; i++)
        printf("%g ", a[i]);
    printf("\n");
    return 0;
}
