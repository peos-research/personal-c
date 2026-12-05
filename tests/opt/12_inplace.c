/* OPTI_INPLACE (x op= y, x = x op y, x++, ++x, x--, --x on a register
   variable as one instruction on its register) and OPTI_ROTATE ((x >> c) |
   (x << (w - c)) as one rotate), in the cases that break them: every width
   (8, 16, 32 and 64 bits, signed and unsigned), every operator, the value
   used and unused, right sides with side effects and calls, x on the right
   too (x ^= x, x = x - x), shifts by variable counts and by constants of
   the width or more (pecc's -O0 meaning, checked only under pecc), mixed
   widths, pointers, a jump landing after the operation (x = c ? y : x + 1),
   statement expressions; every rotate count 0..w for 32 and 64 bits, both
   orders, |, ^ and +, signed operands (not a rotate), x a register
   variable, a memory local, volatile, a narrower type. The expected output
   is gcc's (-O0). code.sh checks the code (one ror per rotate, no round
   trip through a scratch register). */
#include <stdio.h>
#include <stdint.h>

static unsigned long long hash = 5381;
static void mix(unsigned long long v) { hash = hash * 33 + v; }
static void use(void *p) { (void)p; }
static int side;
static int bump(int v) { side += v; return v; }

/* ------------------------------------------------------------------ */
/* x op= y, x = x op y, the value unused and used, for each type (a char or
   short computes in int and is converted back, wrapping as gcc and pecc
   do; the values stay where the int operations are defined: no overflow,
   no negative value shifted left) */

#define OPS(T, NAME)                                                        \
static T NAME##_ops(T x, T y, int n)                                        \
{                                                                           \
    T v = x, w = y;                                                         \
    unsigned long long u = 0;                                               \
    int i;                                                                  \
    for (i = 0; i < n; i++) {                                               \
        v += w; v -= 3; v &= (T)~0x10; v |= 0x21; v ^= w;                   \
        v = v + 5; v = v - w; v = v & (T)0x7f7f7f7f7f7f7f7fULL;             \
        v = v | 2; v = v ^ (T)0x55;                                         \
        v *= 3; v = v * w;                                                  \
        v &= (T)0x0f0f0f0f0f0f0f0fULL;                                      \
        v <<= 1; v = v << 2; v >>= 3; v = v >> 1;                           \
        u += (v += 7); u ^= (v ^= w); u += (v = v - 1);                     \
        v &= 0x3f; u += (v <<= 1);                                          \
        u += (v >>= 2); u -= (v *= 5);                                      \
        w = w + 1;                                                          \
    }                                                                       \
    mix((unsigned long long)v), mix(u);                                     \
    mix((unsigned long long)w);                                             \
    return v;                                                               \
}

OPS(signed char, sc)
OPS(unsigned char, uc)
OPS(short, ss)
OPS(unsigned short, us)
OPS(unsigned, ui)
OPS(unsigned long, ul)

/* signed long: no overflow */
static long sl_ops(long x, long y, int n)
{
    long v = x, w = y, u = 0;
    int i;
    for (i = 0; i < n; i++) {
        v += w; v -= 3; v &= ~0x10L; v |= 0x21; v ^= w;
        v = v + 5; v = v - w; v = v & 0x7fffffffffL; v = v | 2; v = v ^ 0x55;
        v *= 3; v = v * 1000; v >>= 1; v = v >> 1; v <<= 2; v = v << 1;
        u += (v += 7); u ^= (v ^= w); u += (v = v - 1); u -= (v >>= 2);
        v += 0x123456789L; v = v + 0x123456789L; v -= 0x7fffffffL;
        v &= 0xffffffffffL;
        w = w + 1;
    }
    mix(v), mix(u), mix(w);
    return v;
}

/* signed int: no overflow (that is undefined) */
static int si_ops(int x, int y, int n)
{
    int v = x, w = y, u = 0, i;
    for (i = 0; i < n; i++) {
        v += w; v -= 3; v &= ~0x10; v |= 0x21; v ^= w;
        v = v + 5; v = v - w; v = v & 0x7fff; v = v | 2; v = v ^ 0x55;
        v *= 3; v = v * 2; v >>= 1; v = v >> 1; v <<= 2; v = v << 1;
        u += (v += 7); u ^= (v ^= w); u += (v = v - 1); u -= (v >>= 2);
        v &= 0xffff;
        w = w + 1;
    }
    mix(v), mix(u), mix(w);
    return v;
}

/* negative values shifted right (arithmetic, implementation-defined: gcc's
   and pecc's are the same) */
static long neg_shifts(long x, int n)
{
    long v = x, s = 0;
    int a = -1000, i;
    short h = -300;
    signed char c = -7;
    for (i = 0; i < n; i++) {
        v >>= 1; s += v;
        a >>= 1; s += a; a = a - 1000;
        h >>= 1; s += h; h = h - 300;
        c >>= 1; s += c; c = c - 7;
    }
    mix(s), mix(v), mix(a), mix(h), mix(c);
    return s;
}

/* ------------------------------------------------------------------ */
/* ++ and --, value used and unused, every width, pointers */

#define INCS(T, NAME)                                                       \
static T NAME##_incs(T x, int n)                                            \
{                                                                           \
    T v = x, u = 0;                                                         \
    int i;                                                                  \
    for (i = 0; i < n; i++) {                                               \
        v++; ++v; v--; --v; v++;                                            \
        u += v++; u += ++v; u ^= v--; u += --v;                             \
    }                                                                       \
    mix((unsigned long long)v), mix((unsigned long long)u);                 \
    return v;                                                               \
}

INCS(signed char, sc)
INCS(unsigned char, uc)
INCS(short, ss)
INCS(unsigned short, us)
INCS(int, si)
INCS(unsigned, ui)
INCS(long, sl)
INCS(unsigned long, ul)

/* wrap-around of the narrow ones and of unsigned at their limits */
static void inc_wrap(void)
{
    unsigned char uc = 250; signed char sc = 120; unsigned short us = 65530;
    short ss = 32760; unsigned ui = 0xfffffffa; unsigned long ul = ~0UL - 5;
    int i;
    for (i = 0; i < 12; i++) {
        uc++; sc++; us++; ss++; ui++; ul++;
        mix(uc), mix(sc), mix(us), mix(ss), mix(ui), mix(ul);
    }
    for (i = 0; i < 12; i++) {
        mix(uc--), mix(sc--), mix(--us), mix(--ss), mix(ui--), mix(--ul);
    }
    mix(uc), mix(sc), mix(us), mix(ss), mix(ui), mix(ul);
}

struct big { char b[100]; };

static long ptrs(int *a, int n)
{
    int *p = a, *q = a + n, *r;
    struct big bb[4], *bp = bb, *bq;
    long s = 0;
    int i;
    for (i = 0; i < n / 2; i++) {
        s += *p++;
        s += *--q;
        p += 1; p -= 1;
        r = p++;
        s += *r;
        p--;
    }
    bq = bp++;
    bp += 2;
    bp--;
    s += bp - bq;
    s += bp++ - bb;
    s += ++bp - bb;
    s += p - a + (q - a);
    mix(s);
    return s;
}

/* ------------------------------------------------------------------ */
/* right sides with side effects, x on the right, mixed widths */

static int twice(int *p) { *p *= 2; return *p; }

static long sides(int x, int n)
{
    int v = x, k = 1, i;
    long l = x;
    short h = (short)x;
    unsigned char c = (unsigned char)x;
    for (i = 0; i < n; i++) {
        v += bump(i);           /* a call */
        v ^= twice(&k);         /* a call writing a memory local */
        v += (k++, 3);          /* a comma */
        v = v - v;              /* x on the right */
        v += 10 + i;
        v ^= v;
        v = 7 + i;
        v += v;
        v *= v;
        v -= v - 1;
        v = v + (v << 1);
        v = v + i * 2 + v;
        v &= 0xfffff;
        l += v;                 /* long += int */
        l = l + i;
        v += l;                 /* int += long */
        v = v + l;
        v &= 0xfffff;
        h += v;                 /* short += int, truncated */
        h = h - 70000;
        c += 200;               /* unsigned char wraps */
        c = c * 3;
        l += h + c;
        k &= 0xff;
    }
    mix(v), mix(l), mix(h), mix(c), mix(k), mix(side);
    return l;
}

/* a jump landing after the operation: the store is needed by the other way */
static int jumps(int x, int y, int n)
{
    int v = x, w = y, i;
    for (i = 0; i < n; i++) {
        v = (i & 1) ? w : v + 1;
        v = (i & 2) ? v + 3 : w;
        w = (i & 4) && v ? w + 1 : w ^ 5;
        v = w > 3 ? v - 1 : v + 2;
        w += v > 10 || w < 0;
        v = ({ int t = 2; v + t; });
        v = (w++, v + 1);
        v += i ? 1 : 2;
    }
    mix(v), mix(w);
    return v;
}

/* shifts by variable counts, and by constants of the width or more (under
   pecc its -O0 meaning: the count masked by x86; undefined in C, so only
   pecc's own results are checked against the masked count) */
static unsigned long shifts(unsigned x, unsigned long y, int n)
{
    unsigned v = x;
    unsigned long l = y;
    int i, k;
    for (i = 0; i < n; i++) {
        k = i % 31;
        v <<= k; v |= 1; v = v >> (k / 2); v = v << (k & 3);
        l >>= k; l |= 0x8000000000000000UL; l = l << (k * 2);
        l = l >> (k + 1);
    }
    mix(v), mix(l);
#ifdef __PECC__
    {
        unsigned a = x | 1, b = a, c2;
        unsigned long d = y | 1, e = d, f;
        int j;
        for (j = 0; j < 3; j++) {
            a <<= 33; b = b << 1;
            d >>= 65; e = e >> 1;
        }
        c2 = a == b;
        f = d == e;
        a = x; a = a << 32; c2 += a == x;
        mix(c2 + f);
    }
#else
    mix(3);
#endif
    return l ^ v;
}

/* ------------------------------------------------------------------ */
/* rotates: every count, both orders, |, ^, + */

#define ROT32(c)                                                            \
static uint32_t r32_##c(uint32_t x, int n)                                  \
{                                                                           \
    uint32_t v = x, s = 0;                                                  \
    int i;                                                                  \
    for (i = 0; i < n; i++) {                                               \
        s += (v >> c) | (v << (32 - c));                                    \
        s ^= (v << c) | (v >> (32 - c));                                    \
        s += (v >> c) ^ (v << (32 - c));                                    \
        s ^= (v << (32 - c)) ^ (v >> c);                                    \
        s += (v >> c) + (v << (32 - c));                                    \
        s ^= (v << c) + (v >> (32 - c));                                    \
        v = (v >> c) | (v << (32 - c));                                     \
        v = v * 3 + 1;                                                      \
    }                                                                       \
    return s ^ v;                                                           \
}

#define ROT64(c)                                                            \
static uint64_t r64_##c(uint64_t x, int n)                                  \
{                                                                           \
    uint64_t v = x, s = 0;                                                  \
    int i;                                                                  \
    for (i = 0; i < n; i++) {                                               \
        s += (v >> c) | (v << (64 - c));                                    \
        s ^= (v << c) | (v >> (64 - c));                                    \
        s += (v >> c) ^ (v << (64 - c));                                    \
        s ^= (v << (64 - c)) ^ (v >> c);                                    \
        s += (v >> c) + (v << (64 - c));                                    \
        s ^= (v << c) + (v >> (64 - c));                                    \
        v = (v >> c) ^ (v << (64 - c));                                     \
        v = v * 5 + 3;                                                      \
    }                                                                       \
    return s ^ v;                                                           \
}

#define C8(M, a) M(a##0) M(a##1) M(a##2) M(a##3) M(a##4) M(a##5) M(a##6) M(a##7) M(a##8) M(a##9)
ROT32(1) ROT32(2) ROT32(3) ROT32(4) ROT32(5) ROT32(6) ROT32(7) ROT32(8) ROT32(9)
C8(ROT32, 1) C8(ROT32, 2) ROT32(30) ROT32(31)
ROT64(1) ROT64(2) ROT64(3) ROT64(4) ROT64(5) ROT64(6) ROT64(7) ROT64(8) ROT64(9)
C8(ROT64, 1) C8(ROT64, 2) C8(ROT64, 3) C8(ROT64, 4) C8(ROT64, 5)
ROT64(60) ROT64(61) ROT64(62) ROT64(63)

#define R32(c) mix(r32_##c(0x9e3779b9u + c, 5));
#define R64(c) mix(r64_##c(0x9e3779b97f4a7c15ull + c, 5));

static void rotates(void)
{
    R32(1) R32(2) R32(3) R32(4) R32(5) R32(6) R32(7) R32(8) R32(9)
    C8(R32, 1) C8(R32, 2) R32(30) R32(31)
    R64(1) R64(2) R64(3) R64(4) R64(5) R64(6) R64(7) R64(8) R64(9)
    C8(R64, 1) C8(R64, 2) C8(R64, 3) C8(R64, 4) C8(R64, 5)
    R64(60) R64(61) R64(62) R64(63)
}

/* Monocypher's rotr64 as a macro, and a static function (pecc's
   -fopt-inline makes it the macro) */
#define rotr64(x, n) ((x) >> (n) ^ (x) << (64 - (n)))
#define rotl32(x, n) ((x) << (n) | (x) >> (32 - (n)))
static uint64_t rotr64f(uint64_t x, uint64_t n) { return (x >> n) ^ (x << (64 - n)); }

static uint64_t monocypher_like(uint64_t a, uint64_t b, int n)
{
    uint64_t v0 = a, v1 = b, v2 = a ^ b, v3 = ~a;
    uint32_t q = (uint32_t)b;
    int i;
    for (i = 0; i < n; i++) {
        v0 += v1 + v2; v3 = rotr64(v3 ^ v0, 32);
        v2 += v3;      v1 = rotr64(v1 ^ v2, 24);
        v0 += v1;      v3 = rotr64(v3 ^ v0, 16);
        v2 += v3;      v1 = rotr64(v1 ^ v2, 63);
        v0 ^= rotr64f(v1, 7) + rotr64f(v2, 32);
        q = rotl32(q, 7) ^ (uint32_t)v0;
        q += rotl32(q, 13);
    }
    mix(v0), mix(v1), mix(v2), mix(v3), mix(q);
    return v0 ^ v1 ^ v2 ^ v3 ^ q;
}

/* not rotates: counts 0 and w (one shift undefined in C: pecc's -O0
   meaning, checked under pecc only), variable counts, signed x, narrower
   types (promoted to int), a sum of counts that is not w, two different
   variables, volatile and memory x, mixed widths */
static void not_rotates(uint32_t x, uint64_t y, int k)
{
    int32_t sx = 5;
    uint16_t h = 0xabcd;
    uint8_t b = 0x81;
    uint32_t z = x ^ 0x1234, m = x, t;
    volatile uint32_t vx = x;
    uint64_t vy;
    int i;
    for (i = 0; i < 3; i++) {
        mix((x >> k) | (x << (32 - k)));            /* variable count */
        mix((y >> k) ^ (y << (64 - k)));
        mix((sx >> 3) | (sx << 28));                /* signed: sar */
        mix((h >> 3) | (h << 13));                  /* uint16_t: int */
        mix((b >> 1) | (b << 7));
        mix((x >> 3) | (x << 28));                  /* 3 + 28 != 32 */
        mix((x >> 3) | (z << 29));                  /* two variables */
        mix((vx >> 3) | (vx << 29));                /* volatile */
        mix((y >> 3) | ((uint64_t)x << 61));        /* mixed */
        mix(((uint64_t)x >> 3) | ((uint64_t)x << 61)); /* (uint64_t)x */
        mix((m >> 9) + (m << 23));
        x = x * 7 + 1; z = z * 3; h = h + 3; b = b + 1; m = m ^ x;
    }
    use(&m);
#ifdef __PECC__
    t = (x >> 0) | (x << 32);  mix(t == x);
    t = (x >> 0) ^ (x << 32);  mix(t == 0);
    t = (x >> 32) + (x << 0);  mix(t == x + x);
    vy = (y >> 0) ^ (y << 64); mix(vy == 0);
    vy = (y << 0) | (y >> 64); mix(vy == y);
    vy = (y >> 70) | (y << 58); mix(vy == ((y >> 6) | (y << 58)));
#else
    t = 0, vy = 0;
    mix(1), mix(1), mix(1), mix(1), mix(1), mix(1);
#endif
    (void)t, (void)vy;
}

/* x a memory local (its address taken) and a register variable: the same
   values */
static uint32_t rot_memory(uint32_t x, int n)
{
    uint32_t v = x, s = 0;
    int i;
    use(&v);
    for (i = 0; i < n; i++) {
        s += (v >> 11) | (v << 21);
        v = (v << 5) ^ (v >> 27);
        v += i;
    }
    return s ^ v;
}

int main(void)
{
    int arr[10] = { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3 };

    mix(sc_ops(5, 3, 7));
    mix(uc_ops(250, 9, 7));
    mix(ss_ops(-30000, 1234, 7));
    mix(us_ops(65000, 999, 7));
    mix(ui_ops(0xdeadbeef, 0x1234567, 7));
    mix(ul_ops(0xdeadbeefcafef00dUL, 0x123456789UL, 7));
    mix(sl_ops(-123456789L, 98765L, 7));
    mix(si_ops(1000, 77, 7));
    mix(neg_shifts(-123456789012L, 9));
    printf("ops %016llx\n", hash);
    mix(sc_incs(120, 9));
    mix(uc_incs(250, 9));
    mix(ss_incs(32760, 9));
    mix(us_incs(65530, 9));
    mix(si_incs(-5, 9));
    mix(ui_incs(0xfffffff0u, 9));
    mix(sl_incs(-1, 9));
    mix(ul_incs(~0UL - 9, 9));
    inc_wrap();
    mix(ptrs(arr, 10));
    printf("incs %016llx\n", hash);
    mix(sides(13, 9));
    mix(jumps(1, 2, 9));
    mix(shifts(0x12345678, 0x8765432112345678UL, 40));
    printf("sides %016llx\n", hash);
    rotates();
    printf("rotates %016llx\n", hash);
    mix(monocypher_like(0x0123456789abcdefULL, 0xfedcba9876543210ULL, 9));
    not_rotates(0xcafebabe, 0x0123456789abcdefULL, 5);
    mix(rot_memory(0x13579bdf, 9));
    printf("more %016llx\n", hash);
    return 0;
}
