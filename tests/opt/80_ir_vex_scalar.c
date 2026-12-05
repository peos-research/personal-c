/* Scalar floating point at a level with AVX (-fopt-irvex): every SSE
   instruction on xmm in its VEX form, made by the IR's lowering and by the
   code generator (functions the IR leaves as they were: a variable-length
   array), which the lifter takes back as the legacy ones: arithmetic with
   registers, slots, .rodata and memory, every comparison with NaNs,
   selects, min and max, square roots, the rounding modes, fabs, the
   conversions both ways (float, double, long double, int, unsigned and
   long), arguments and results in xmm0-xmm7 and on the stack, a struct of
   two doubles returned in xmm0 and xmm1, variadic doubles (the register
   save area), a thread-local double, float locals in xmm8-xmm15 across
   calls, bit casts. code.rc checks the objects have no legacy SSE
   instruction on xmm. The expected output is gcc's. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <stdint.h>

static __thread double tls_d = 1.25;
static volatile double vz = 0.0;

__attribute__((noinline)) static double keep(double x) { return x; }
__attribute__((noinline)) static float keepf(float x) { return x; }

static double arith(double a, double b, float c, float d)
{
    double r = a * b + (double)(c / d) - a / 3.0;
    float s = c * 0.5f - d + 1.0f / c;
    return r + s * (double)s - (a - b) * 0.125;
}

static int cmps(double a, double b)
{
    return (a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 | (a == b) << 4 | (a != b) << 5
        | (a != a || b != b) << 6 | !(a >= b) << 7;
}

static int cmpsf(float a, float b)
{
    return (a < b) | (a <= b) << 1 | (a > b) << 2 | (a >= b) << 3 | (a == b) << 4 | (a != b) << 5;
}

static float fsel(float a, float b) { return a < b ? a : b; }
static double dsel(double a, double b, int k) { return k > 3 ? a : b; }

static double rounds(double x)
{
    return __builtin_floor(x) * 1000.0 + __builtin_ceil(x) * 100.0 + __builtin_trunc(x) * 10.0
        + __builtin_round(x) + __builtin_sqrt(__builtin_fabs(x)) + __builtin_fmin(x, 0.5)
        + __builtin_fmax(x, -0.5);
}

static float roundsf(float x)
{
    return __builtin_floorf(x) * 100.0f + __builtin_ceilf(x) * 10.0f + __builtin_sqrtf(__builtin_fabsf(x))
        + __builtin_fminf(x, 2.0f) + __builtin_fmaxf(x, -2.0f);
}

static long convs(double x, float y, int i, unsigned u, long l, unsigned long ul)
{
    double d = (double)i + (double)u + (double)l + (double)ul * 0.5;
    float f = (float)i - (float)u + (float)l + (float)(ul >> 11);
    long r = (long)x + (int)y + (long)(d * 1e-9) + (long)(f * 1e-6f);
    unsigned long q = (unsigned long)(__builtin_fabs(x) * 1e6) + (unsigned)(__builtin_fabsf(y) * 3.0f);
    return r ^ (long)q ^ (long)__builtin_lrint(x * 7.5) ^ (long)(float)x;
}

static long double ld(double x, float y)
{
    long double a = x, b = y;
    double back = (double)(a * b);
    float fb = (float)(a + b);
    return a / 3 + back + fb;
}

static double many(double a, double b, double c, double d, double e, double f, double g, double h,
                   double i, double j, float k, float l)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l;
}

struct pair { double x, y; };
struct pf { float a, b, c; };

static struct pair mkpair(double x, double y) { struct pair p = { x * y, x - y }; return p; }
static struct pf mkpf(float a) { struct pf p = { a, a * 2, a * 3 }; return p; }

static double vsum(int n, ...)
{
    va_list ap;
    double s = 0;
    va_start(ap, n);
    while (n--)
        s = s * 1.5 + va_arg(ap, double);
    va_end(ap);
    return s;
}

/* a variable-length array: the IR leaves the function as it was (the
   code generator's VEX code runs as made) */
static double vla(int n, double x)
{
    double a[n];
    float b[n];
    int i;
    double s = 0;
    for (i = 0; i < n; i++) {
        a[i] = x * i;
        b[i] = (float)a[i] - 0.5f;
    }
    for (i = 0; i < n; i++)
        s += a[i] * b[i] + (b[i] < 2.0f ? (double)b[i] : -1.0) + (double)(int)a[i];
    return s + (float)s;
}

/* many float locals live across calls (xmm8-xmm15) */
static float regs(float x)
{
    float a = x, b = x * 2, c = x * 3, d = x * 4, e = x * 5, f = x * 6, g = x * 7, h = x * 8;
    int k;
    for (k = 0; k < 4; k++) {
        a += keepf(b) * c;
        b += keepf(c) * d;
        c -= keepf(d) * e;
        d += keepf(e) - f;
        e = e * 0.5f + keepf(f) * g;
        f = f - keepf(g) / h;
        g = g + h * 0.25f;
        h = h * 1.5f;
    }
    return a + b + c + d + e + f + g + h;
}

static uint64_t bits(double x)
{
    uint64_t u;
    uint32_t v;
    float f = (float)x;
    memcpy(&u, &x, 8);
    memcpy(&v, &f, 4);
    return u ^ ((uint64_t)v << 7);
}

static double frombits(uint64_t u)
{
    double d;
    memcpy(&d, &u, 8);
    return d * 2;
}

int main(void)
{
    double nan = vz / vz, vals[] = { -2.5, -0.75, 0.0, 0.5, 1.5, 2.5, 1e10, nan };
    int i, j;
    unsigned acc = 0;
    unsigned long lacc = 0;
    double dacc = 0;
    float facc = 0;
    for (i = 0; i < 8; i++)
        for (j = 0; j < 8; j++) {
            acc = acc * 3 + cmps(vals[i], vals[j]) + cmpsf((float)vals[i], (float)vals[j]);
            if (i < 7 && j < 7) {
                facc += fsel((float)vals[i], (float)vals[j]) * 0.25f;
                dacc += dsel(vals[i], vals[j], i + j) * 0.125;
            }
        }
    printf("cmp %u %a %a\n", acc, facc, dacc);
    for (i = 0; i < 7; i++) {
        double x = vals[i] * 1.25 + 0.3;
        printf("r %a %a %a\n", rounds(x), (double)roundsf((float)x), arith(x, keep(x + 1), (float)x + 3, 2.5f));
        if (i < 6)
            lacc = lacc * 31 + (unsigned long)convs(x, (float)x, i - 3, (unsigned)i * 4000000000u, -7L * i, 0xfffffffffffff000ul >> i);
        printf("ld %a\n", (double)ld(x, (float)(x * 3)));
    }
    printf("conv %lu\n", lacc);
    {
        struct pair p = mkpair(keep(3.5), keep(1.25));
        struct pf q = mkpf(keepf(1.5f));
        printf("many %a pair %a %a pf %a %a %a\n", many(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12), p.x, p.y,
               q.a, q.b, q.c);
    }
    printf("var %a\n", vsum(10, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0, 8.0, 9.0, 10.0));
    tls_d = tls_d * keep(3.0) + 0.5;
    printf("tls %a\n", tls_d);
    printf("vla %a %a\n", vla(5, 1.25), vla(9, -0.5));
    printf("regs %a\n", (double)regs(keepf(0.75f)));
    printf("bits %llx %a\n", (unsigned long long)bits(keep(-3.75)), frombits(0x3ff8000000000000ull));
    return 0;
}
