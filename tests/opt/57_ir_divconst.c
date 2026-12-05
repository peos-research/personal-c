/* Unsigned division and remainder by constants (ir_divconst): each
   divisor's quotients and remainders of dividends at the edges (0, 1,
   around d, its multiples, the type's top) and of pseudo-random ones,
   summed per divisor. The divisors take each of the pass's forms: one
   multiplication and a shift (10, 0xffff, 641), the one with an addition
   (7, 19, 0x7fffffff: m takes N+1 bits), a comparison (above 2^(N-1)),
   and powers of two (ir_divpow2's) beside them; 32 and 64 bits; a
   quotient and a remainder of the same operands; a loop as Wuffs'
   premultiplication (x * a / 0xffff). */
#include <stdio.h>

static unsigned long long rs = 0x2545f4914f6cdd1dull;
static unsigned long long rnd(void)
{
    rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17;
    return rs;
}

#define D32(n, d)                                                                       \
    static __attribute__((noinline)) unsigned q32_##n(unsigned x) { return x / (d); }  \
    static __attribute__((noinline)) unsigned r32_##n(unsigned x) { return x % (d); }  \
    static __attribute__((noinline)) unsigned qr32_##n(unsigned x) { return x / (d) * 3 + x % (d); }
#define D64(n, d)                                                                       \
    static __attribute__((noinline)) unsigned long long q64_##n(unsigned long long x) { return x / (d); } \
    static __attribute__((noinline)) unsigned long long r64_##n(unsigned long long x) { return x % (d); } \
    static __attribute__((noinline)) unsigned long long qr64_##n(unsigned long long x) { return x / (d) * 3 + x % (d); }

D32(3, 3u) D32(5, 5u) D32(7, 7u) D32(10, 10u) D32(19, 19u) D32(255, 255u) D32(641, 641u)
D32(1000, 1000u) D32(ffff, 0xffffu) D32(10001, 0x10001u) D32(1e9, 1000000000u)
D32(7fffffff, 0x7fffffffu) D32(80000001, 0x80000001u) D32(fffffffe, 0xfffffffeu)
D32(ffffffff, 0xffffffffu) D32(16, 16u) D32(80000000, 0x80000000u)
D64(3, 3ull) D64(7, 7ull) D64(10, 10ull) D64(19, 19ull) D64(641, 641ull) D64(ffff, 0xffffull)
D64(1e9, 1000000000ull) D64(ffffffff, 0xffffffffull) D64(100000001, 0x100000001ull)
D64(1e19, 10000000000000000000ull) D64(7fffffffffffffff, 0x7fffffffffffffffull)
D64(8000000000000001, 0x8000000000000001ull) D64(ffffffffffffffff, 0xffffffffffffffffull)
D64(16, 16ull)

typedef unsigned (*f32)(unsigned);
typedef unsigned long long (*f64)(unsigned long long);

static void check32(const char *name, unsigned d, f32 q, f32 r, f32 qr)
{
    static const unsigned edges[] = { 0, 1, 2, 0x7fffffffu, 0x80000000u, 0xfffffffeu, 0xffffffffu };
    unsigned long long sum = 0;
    int i, bad = 0;
    unsigned x;
    for (i = 0; i < 7 + 7 + 2000; i++) {
        x = i < 7 ? edges[i] : i < 14 ? d * (unsigned)(i - 7) + (unsigned)(i % 3) - 1 : (unsigned)rnd() >> (rnd() % 32);
        if (q(x) != x / d || r(x) != x % d || qr(x) != x / d * 3 + x % d)
            bad++;
        sum = sum * 31 + q(x) * 7 + r(x) + qr(x);
    }
    printf("32 %-18s %016llx %s\n", name, sum, bad ? "WRONG" : "ok");
}

static void check64(const char *name, unsigned long long d, f64 q, f64 r, f64 qr)
{
    static const unsigned long long edges[] = { 0, 1, 2, 0xffffffffull, 0x100000000ull,
        0x7fffffffffffffffull, 0x8000000000000000ull, 0xfffffffffffffffeull, 0xffffffffffffffffull };
    unsigned long long sum = 0, x;
    int i, bad = 0;
    for (i = 0; i < 9 + 7 + 2000; i++) {
        x = i < 9 ? edges[i] : i < 16 ? d * (unsigned long long)(i - 9) + (unsigned long long)(i % 3) - 1
            : rnd() >> (rnd() % 64);
        if (q(x) != x / d || r(x) != x % d || qr(x) != x / d * 3 + x % d)
            bad++;
        sum = sum * 31 + q(x) * 7 + r(x) + qr(x);
    }
    printf("64 %-18s %016llx %s\n", name, sum, bad ? "WRONG" : "ok");
}

/* Wuffs' premultiplication: 8-bit colour by alpha in 16 bits, / 0xffff */
static __attribute__((noinline)) void premul(unsigned *p, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        unsigned v = p[i], a = v >> 24, a16 = a * (0x101 * 0x101);
        unsigned r = 0xff & (v >> 16), g = 0xff & (v >> 8), b = 0xff & v;
        r = ((r * a16) / 0xffff) >> 8;
        g = ((g * a16) / 0xffff) >> 8;
        b = ((b * a16) / 0xffff) >> 8;
        p[i] = a << 24 | r << 16 | g << 8 | b;
    }
}

#define C32(n, d) check32(#n, d, q32_##n, r32_##n, qr32_##n)
#define C64(n, d) check64(#n, d, q64_##n, r64_##n, qr64_##n)

int main(void)
{
    unsigned px[256 * 4];
    unsigned long long sum = 0;
    int i;
    C32(3, 3u); C32(5, 5u); C32(7, 7u); C32(10, 10u); C32(19, 19u); C32(255, 255u); C32(641, 641u);
    C32(1000, 1000u); C32(ffff, 0xffffu); C32(10001, 0x10001u); C32(1e9, 1000000000u);
    C32(7fffffff, 0x7fffffffu); C32(80000001, 0x80000001u); C32(fffffffe, 0xfffffffeu);
    C32(ffffffff, 0xffffffffu); C32(16, 16u); C32(80000000, 0x80000000u);
    C64(3, 3ull); C64(7, 7ull); C64(10, 10ull); C64(19, 19ull); C64(641, 641ull); C64(ffff, 0xffffull);
    C64(1e9, 1000000000ull); C64(ffffffff, 0xffffffffull); C64(100000001, 0x100000001ull);
    C64(1e19, 10000000000000000000ull); C64(7fffffffffffffff, 0x7fffffffffffffffull);
    C64(8000000000000001, 0x8000000000000001ull); C64(ffffffffffffffff, 0xffffffffffffffffull);
    C64(16, 16ull);
    for (i = 0; i < 256 * 4; i++)
        px[i] = (unsigned)(i % 256) << 24 | (unsigned)rnd() & 0xffffff;
    premul(px, 256 * 4);
    for (i = 0; i < 256 * 4; i++)
        sum = sum * 31 + px[i];
    printf("premul %016llx\n", sum);
    return 0;
}
