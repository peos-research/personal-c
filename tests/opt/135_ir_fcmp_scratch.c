/* A floating comparison whose one operand lives in xmm0 or xmm1 and ends
   there, the other one not in a register (a constant, a value in a slot):
   x86_64-ir.c's xs_fcmp takes xmm0 and xmm1 as temporaries and must not
   load one operand over the other (it did: a parameter in xmm0 compared
   with a constant under olt, ole, ugt or uge, whose operands swap, was
   compared with itself, so `a < 0` was false for -1 and Math.sign(-1) of
   a script engine built at -O2 was 1). Every predicate with the value as
   the first and as the second parameter, doubles and floats, as a
   branch, a select and a value; and the other code that takes xmm0 or
   xmm1 as a temporary beside a parameter in them (square roots,
   conversions, rounding, minimum and maximum, signs, arithmetic with
   constants, fma, bit casts). Doubles are printed as their bits, a NaN as one value. The
   expected output is gcc's (-O2 -fno-builtin -ffp-contract=off). */
#include <math.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#define NI __attribute__((noinline))
/* (a NaN as one value: which operand's sign and payload an operation keeps is the compiler's choice) */
static unsigned long long B(double d)
{
    unsigned long long u;
    memcpy(&u, &d, 8);
    return d != d ? 0x7ff8000000000000ull : u;
}
/* comparisons with a constant, each predicate, the value in xmm0 or xmm1 */
NI static double lt0(double a) { if (isnan(a) || a == 0.0) return a; if (a < 0) return -1; return 1; }
NI static int c1(double a) { return a < 0; }
NI static int c2(double a) { return a <= 0; }
NI static int c3(double a) { return a > 0; }
NI static int c4(double a) { return a >= 0; }
NI static int c5(double a) { return a == 0; }
NI static int c6(double a) { return a != 0; }
NI static int c7(double a) { return 0 < a; }
NI static int c8(double a) { return 1.5 > a; }
NI static int d1(double x, double b) { return b < 0; }
NI static int d2(double x, double b) { return b > 2; }
NI static int d3(double x, double b) { return 3 >= b; }
NI static int d4(double x, double b) { return b == x; }
NI static int d5(double x, double b) { return x < b; }
NI static int d6(double x, double b) { return b < x; }
NI static double e1(double a) { return a < 0 ? -a : a; }
NI static double e2(double x, double b) { return b < 0 ? x : b; }
NI static double e3(double x, double b) { if (b < 1) return x + 1; return b - 1; }
NI static double e4(double x, double b) { if (x > 1) return b + 1; return x - 1; }
NI static float f1(float a) { return a < 0 ? -1.0f : 1.0f; }
NI static int f2(float x, float b) { return b <= 0.5f; }
/* other users of xmm0/xmm1 as scratch */
NI static double s1(double x, double b) { return sqrt(b); }
NI static double s2(double a) { return sqrt(a); }
NI static double s3(double x, double b) { return sqrt(b) + x; }
NI static double i1(double x, double b, int n) { return (double)n + b; }
NI static double i2(double x, double b, long n) { return (double)n * x + b; }
NI static double i3(double x, double b, int n) { return (double)n; }
NI static float v1(float x, double b) { return (float)b; }
NI static double v2(double x, float b) { return (double)b; }
NI static double r1(double x, double b) { return floor(b); }
NI static double r2(double x, double b) { return ceil(b) + trunc(x); }
NI static double m1(double x, double b) { return b < x ? b : x; }
NI static double m2(double x, double b) { return x > b ? x : b; }
NI static double m3(double x, double b) { return fabs(b) + x; }
NI static double m4(double x, double b) { return -b; }
NI static double m5(double x, double b) { return copysign(x, b); }
NI static double a1(double x, double b) { return b + 1.25; }
NI static double a2(double x, double b) { return 2.5 - b; }
NI static double a3(double x, double b) { return 3.0 / b * x; }
NI static double a4(double x, double b) { return fma(x, b, 0.5); }
NI static double a5(double x, double b) { return fma(b, 2.0, x); }
NI static long t1(double x, double b) { return (long)b; }
NI static uint64_t t2(double x, double b) { uint64_t u; memcpy(&u, &b, 8); return u; }
NI static double t3(double x, uint64_t u) { double d; memcpy(&d, &u, 8); return d + x; }
NI static int z1(double a) { return a < 0 ? -1 : a > 0 ? 1 : 0; }
NI static int z2(double x, double b) { return (x < 0) + 2 * (b < 0) + 4 * (0 < b) + 8 * (b <= x) + 16 * (1 > x); }
NI static double z3(double x, double b) { double r = 0; if (b > 0.5) r += x; if (x < 0.5) r += b; if (0.25 < b) r -= 1; return r; }
static const double V[] = { -1.0, 2.5, -0.0, 0.0, 0.0 / 0.0, 1.0, 0.5, -3.75, 1e300, -1e-300 };
int main(void)
{
    int n = sizeof V / sizeof V[0];
    for (int i = 0; i < n; i++) {
        double a = V[i];
        printf("%llx: %llx %d%d%d%d%d%d%d%d %llx %llx %d %llx\n", B(a), B(lt0(a)), c1(a), c2(a), c3(a), c4(a), c5(a), c6(a), c7(a), c8(a),
               B(e1(a)), B((double)f1((float)a)), z1(a), B(s2(a)));
        for (int j = 0; j < n; j++) {
            double b = V[j];
            printf(" %llx,%llx: %d%d%d%d%d%d %llx %llx %llx %d | %llx %llx %llx %llx %llx %llx %llx %llx | %llx %llx %llx %llx %llx %llx | %llx %llx %llx %llx %llx | %ld %llx %llx | %d %llx\n", B(a), B(b),
                   d1(a, b), d2(a, b), d3(a, b), d4(a, b), d5(a, b), d6(a, b), B(e2(a, b)), B(e3(a, b)), B(e4(a, b)), f2((float)a, (float)b),
                   B(s1(a, b)), B(s3(a, b)), B(i1(a, b, i - j)), B(i2(a, b, (long)i * 7 - j)), B(i3(a, b, j - 3)), B((double)v1((float)a, b)), B(v2(a, (float)b)), B(r1(a, b)),
                   B(r2(a, b)), B(m1(a, b)), B(m2(a, b)), B(m3(a, b)), B(m4(a, b)), B(m5(a, b)),
                   B(a1(a, b)), B(a2(a, b)), B(a3(a, b)), B(a4(a, b)), B(a5(a, b)),
                   fabs(b) < 1e18 ? t1(a, b) : 0L, (unsigned long long)t2(a, b), B(t3(a, (uint64_t)j << 52)),
                   z2(a, b), B(z3(a, b)));
        }
    }
    return 0;
}
