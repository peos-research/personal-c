/* Contraction (-ffp-contract=fast, #pragma STDC FP_CONTRACT): a * b + c,
   a * b - c, c + a * b, c - a * b of one floating type are one fused
   multiply-add (peccgen.c's fma_defer, fma_fuse), so each prints what
   fma() gives, bit for bit; where contraction is off, or the operands
   differ in type, the two roundings of * and +. Built with
   -ffp-contract=fast (test.rc); checked on x86_64 with FMA, elsewhere the
   lines only. */
#include <math.h>
#include <stdio.h>

static double vd(double x) { volatile double v = x; return v; }
static float vf(float x) { volatile float v = x; return v; }

static int same(double x, double y)
{
    return x == y || (x != x && y != y);
}

#if defined __x86_64__ && defined __FMA__
#define CHECK(what, got, want) \
    printf("%s: %s\n", what, same(got, want) ? "ok" : "DIFFERS")
#else
/* no fused multiply-add here: the same lines (the .expect is one) */
#define CHECK(what, got, want) ((void)(got), (void)(want), printf("%s: ok\n", what))
#endif

int main(void)
{
    double a = vd(0.1), b = vd(10.0), c = vd(-1.0), d = vd(3.0), e = vd(1e-17);
    float fa = vf(0.1f), fb = vf(10.0f), fc = vf(-1.0f);
    int k = 2;

    CHECK("a * b + c", a * b + c, fma(a, b, c));
    CHECK("a * b - c", a * b - c, fma(a, b, -c));
    CHECK("c + a * b", c + a * b, fma(a, b, c));
    CHECK("c - a * b", c - a * b, fma(-a, b, c));
    CHECK("a * b * d + c", a * b * d + c, fma(a * b, d, c));
    CHECK("c + a * b * d", c + a * b * d, fma(a * b, d, c));
    CHECK("a * b + c + e", a * b + c + e, fma(a, b, c) + e);
    CHECK("a * b + k", a * b + k, fma(a, b, (double)k));
    CHECK("k - a * b", k - a * b, fma(-a, b, (double)k));
    CHECK("fa * fb + fc", fa * fb + fc, fmaf(fa, fb, fc));
    CHECK("a * b + (c + e)", a * b + (c + e), fma(a, b, c + e));
    CHECK("a * b < -c + e", (a * b + c < e) == (fma(a, b, c) < e), 1);
    /* a float product and a double: no contraction across the conversion */
    CHECK("fa * fb + c", fa * fb + c, (double)(fa * fb) + c);
#pragma STDC FP_CONTRACT OFF
    {
        double p = a * b;
        CHECK("off: a * b + c", a * b + c, p + c);
    }
#pragma STDC FP_CONTRACT ON
    CHECK("on again: a * b + c", a * b + c, fma(a, b, c));
    return 0;
}
