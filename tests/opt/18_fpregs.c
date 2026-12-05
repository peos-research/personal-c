/* OPTI_FPREGS: in a function without asm, float and double locals and
   parameters in xmm8-xmm15 (stored around each call where it calls); and
   __builtin_bit_cast,
   which makes such helpers one expression (OPTI_INLINE). Each function
   below calls nothing (a leaf) unless it says so; main() prints, in
   hexadecimal floating point. The cases: arithmetic with a register
   variable on either side, comparisons (NaN too), unary minus, compound
   assignments and increments, conversions to and from int, long,
   unsigned, float and double, more locals than xmm8-xmm15, parameters past
   the eight xmm ones (on the stack), float and double mixed, ternaries,
   loops, a local whose address is taken (memory), arrays and structs of
   doubles (memory), functions that call (one inlined at -O2; one whose
   callee writes xmm8-xmm15 itself), one with asm, bit casts both ways at both widths, of constants and inside
   inlined helpers. The expected output is gcc's (-O0); __builtin_bit_cast
   is a union for gcc. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#ifdef __PECC__
#define BITS(T, x) __builtin_bit_cast(T, x)
#else
#define BITS(T, x) ({ union { __typeof__(x) a; T b; } u_ = { .a = (x) }; u_.b; })
#endif

static inline uint64_t bits(double x) { return BITS(uint64_t, x); }
static inline double from_bits(uint64_t u) { return BITS(double, u); }
static inline uint32_t fbits(float x) { return BITS(uint32_t, x); }
static inline float from_fbits(uint32_t u) { return BITS(float, u); }
static inline double absd(double x) { return from_bits(bits(x) & 0x7fffffffffffffffull); }

static double poly(double r)
{
    double z = r * r, a = 1.0 + z * 0.5, b = 0.25 + z * 0.125;
    return r * (a + z * z * b);
}

static double ops(double x, double y)
{
    double s = x + y, d = x - y, p = x * y, q = x / y, n = -x;
    s += d;
    p -= q;
    q *= n;
    d /= 3;
    n = -n * 2;
    return s + d * 10 + p * 100 + q * 1000 + n;
}

static int cmps(double x, double y)
{
    int r = 0;
    r = r * 2 + (x < y);
    r = r * 2 + (x <= y);
    r = r * 2 + (x > y);
    r = r * 2 + (x >= y);
    r = r * 2 + (x == y);
    r = r * 2 + (x != y);
    r = r * 2 + !x;
    r = r * 2 + (y < x);
    return r;
}

static double conv(int i, long l, unsigned u, float f)
{
    double d = i, e = l, g = u, h = f;
    float k = (float)(d + e);
    int back = (int)(g + h);
    long lb = (long)(h * 1000);
    return d + e + g + h + k + back + lb + (double)(float)h;
}

static double incs(double x)
{
    double y = x;
    y++;
    ++y;
    y--;
    double z = y++ + ++y;
    return y + z;
}

/* more float locals than xmm8-xmm15: the most used get them */
static double many(double x)
{
    double a = x + 1, b = x + 2, c = x + 3, d = x + 4, e = x + 5, f = x + 6;
    double g = x + 7, h = x + 8, i = x + 9, j = x + 10, k = x + 11, l = x + 12;
    for (int n = 0; n < 4; n++) {
        a = a * b - c; b = b * c - d; c = c * d - e; d = d * e - f;
        e = e * f - g; f = f * g - h; g = g * h - i; h = h * i - j;
        i = i * j - k; j = j * k - l; k = k * l - a; l = l * a - b;
        a /= 1e3; b /= 1e3; c /= 1e3; d /= 1e3; e /= 1e3; f /= 1e3;
        g /= 1e3; h /= 1e3; i /= 1e3; j /= 1e3; k /= 1e3; l /= 1e3;
    }
    return a + b + c + d + e + f + g + h + i + j + k + l;
}

/* ten double parameters: the last two on the stack */
static double params(double a, double b, double c, double d, double e, double f, double g, double h,
                     double i, double j)
{
    return a - b + c * d - e / f + g * h - i + j * a;
}

static float mixed(float a, double b, float c)
{
    float t = a * c;
    double u = b + t;
    t = (float)(u * a);
    return t > c ? t - c : c - t;
}

static double loop(int n)
{
    double s = 0, t = 1;
    for (int i = 0; i < n; i++) {
        s += t / (i + 1);
        t = -t;
    }
    return s;
}

/* its address is taken: memory */
static double addr(double x)
{
    double m = x * 2;
    double *p = &m;
    *p += 1;
    return m * x;
}

struct pt { double x, y; };

static double arr(double x)
{
    double a[4] = { x, x * 2, x * 3, x * 4 };
    struct pt p = { a[1], a[3] };
    double s = 0;
    for (int i = 0; i < 4; i++)
        s += a[i];
    return s + p.x * p.y;
}

/* calls (inlined at -O2) */
static double callee(double x) { return x * 3; }
static double caller(double x)
{
    double a = x + 1, b = callee(a), c = a * b;
    return c - callee(c);
}

/* a callee that writes xmm8-xmm15 (its own register variables) */
__attribute__((noinline)) static double clobber(double x)
{
    volatile double a = x, b = a * 2, c = b * 3, d = c * 4, e = d * 5, f = e * 6, g = f * 7, h = g * 8;
    double s = a + b + c + d + e + f + g + h, t = s * s, u = t - s, v = u / 3, w = v + 1, z = w * w;
    return (z > 0) + (t > u) + a - b * 0.25 + (w != v);
}

/* register variables kept across the calls */
static double work(double x, int n)
{
    double acc = 0, scale = x * 0.5, base = x + 1;
    for (int i = 0; i < n; i++) {
        acc += base * scale + i;
        acc -= scale / (i + 1);
        if (i % 3 == 0)
            acc += clobber(acc) * 1e-9;
        base = base * 1.0001;
    }
    return acc + base + scale;
}

/* asm: none */
static double withasm(double x)
{
    double y = x * x;
    __asm__ volatile("" ::: "memory");
    return y + x;
}

static double bitcasts(double x, float f)
{
    uint64_t u = bits(x);
    uint32_t v = fbits(f);
    double a = absd(-x), b = from_bits(u ^ 0x8000000000000000ull), c = from_fbits(v + 1);
    double k = from_bits(0x3ff8000000000000ull) + BITS(float, 0x40490fdbu);
    uint64_t w = BITS(uint64_t, 2.5);
    int64_t s = BITS(int64_t, -0.0);
    return a + b + c + k + (double)(w >> 52) + (double)(s >> 63) + (double)(BITS(uint32_t, 1.0f) >> 23);
}

/* a bit cast returned as it is (regvars' first pass reads it too) */
static double __attribute__((noinline)) pow2i(int k)
{
    return BITS(double, (uint64_t)(k + 1023) << 52);
}

static float __attribute__((noinline)) f_of(uint32_t u)
{
    return BITS(float, u);
}

int main(void)
{
    double nan = from_bits(0x7ff8000000000000ull);
    printf("%a\n", poly(0.75));
    printf("%a %a\n", ops(3.5, -1.25), ops(-0.0, 7));
    printf("%d %d %d %d\n", cmps(1, 2), cmps(2, 2), cmps(nan, 1), cmps(0, nan));
    printf("%a %a\n", conv(-7, 1L << 40, 4000000000u, 2.75f), conv(3, -5, 0, -0.5f));
    printf("%a %a\n", incs(0.5), incs(-3));
    printf("%a\n", many(0.125));
    printf("%a\n", params(1, 2, 3, 4, 5, 6, 7, 8, 9, 10));
    printf("%a %a\n", (double)mixed(1.5f, 2.25, 0.5f), (double)mixed(-3, 1e10, 2));
    printf("%a %a\n", loop(10), loop(1001));
    printf("%a %a\n", addr(1.5), arr(0.25));
    printf("%a %a\n", caller(2), withasm(1.75));
    printf("%a %a\n", work(1.25, 50), work(-3, 7));
    printf("%a %a\n", bitcasts(1.5, 2.5f), bitcasts(-0.0, -1.0f));
    printf("%a %a %a\n", pow2i(10), pow2i(-1000), (double)f_of(0x3fc00000u));
    return 0;
}
