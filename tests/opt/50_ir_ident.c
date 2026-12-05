/* The IR's identities with one constant operand (peccir.c ir_fold_ident):
   x * 0, x & 0 and the high half of x * 0 are 0; x + 0, x - 0, x | 0,
   x ^ 0, x * 1 and shifts by 0 are x, at every width (a narrow result
   keeps only its own bits); 0 - x, 0 << x and 0 >> x stay what they are.
   The products of unsigned __int128 made from 64-bit values (the high
   halves 0: one mul, code.rc looks at hi and mul_lo), and signed ones (the
   high halves the sign: not 0). The expected output is gcc's (-O0). */
#include <stdio.h>
#include <stdint.h>

typedef unsigned __int128 u128;
typedef __int128 s128;

#define PR(n, x) printf("%s %016llx%016llx\n", n, (unsigned long long)((u128)(x) >> 64), (unsigned long long)(x))

__attribute__((noinline)) uint64_t hi(uint64_t a, uint64_t b) { return (uint64_t)(((u128)a * b) >> 64); }
__attribute__((noinline)) u128 mul_lo(uint64_t a, uint64_t b) { return (u128)a * b; }
__attribute__((noinline)) s128 smul(int64_t a, int64_t b) { return (s128)a * b; }
__attribute__((noinline)) u128 mixed(u128 a, uint64_t b) { return a * b; }

static volatile int vz = 0, vo = 1;

/* constants the IR sees after inlining and propagation */
static inline long k0(void) { return 0; }
static inline long k1(void) { return 1; }

__attribute__((noinline)) long ops64(long x, int s)
{
    long z = k0(), o = k1();
    return (x * z) + (x & z) * 3 + (x + z) * 5 + (x - z) * 7 + (x | z) * 11 + (x ^ z) * 13 + (x * o) * 17
        + (x << z) * 19 + ((unsigned long)x >> z) * 23 + (x >> z) * 29 + (z - x) * 31 + (z << s) * 37
        + (long)((unsigned long)z >> s) * 41;
}

__attribute__((noinline)) unsigned ops32(unsigned x, int y)
{
    unsigned z = (unsigned)k0(), o = (unsigned)k1();
    unsigned w = x * 0x10001u + (unsigned)y;     /* high bits in play */
    return (w + z) ^ ((w - z) << 1) ^ ((w | z) << 2) ^ ((w ^ z) << 3) ^ ((w * o) << 4) ^ (w * z) ^ ((w << z) << 5)
        ^ ((w >> z) << 6) ^ (unsigned)((int)w >> z) ^ (z - w);
}

__attribute__((noinline)) int ops8(signed char c, unsigned char u)
{
    signed char z = (signed char)k0();
    signed char a = (signed char)(c + z), b = (signed char)(c * k1());
    unsigned char d = (unsigned char)(u ^ z), e = (unsigned char)(u - z);
    short s = (short)((short)c * (short)k1() + z);
    return a * 1000000 + b * 10000 + d * 100 + e + s;
}

int main(void)
{
    uint64_t v[] = { 0, 1, 2, 3, 0xffffffffull, 0x100000000ull, 0x7fffffffffffffffull, 0x8000000000000000ull,
                     0xffffffffffffffffull, 0x123456789abcdef0ull, 0xfedcba9876543210ull, 1000000007ull };
    int n = (int)(sizeof v / sizeof v[0]), i, j;
    char name[32];
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) {
            snprintf(name, sizeof name, "hi %d %d", i, j);
            printf("%s %016llx\n", name, (unsigned long long)hi(v[i], v[j]));
            snprintf(name, sizeof name, "lo %d %d", i, j);
            PR(name, mul_lo(v[i], v[j]));
            snprintf(name, sizeof name, "s %d %d", i, j);
            PR(name, smul((int64_t)v[i], (int64_t)v[j]));
            snprintf(name, sizeof name, "m %d %d", i, j);
            PR(name, mixed(((u128)v[j] << 64) | v[i], v[(i + j) % n]));
        }
    for (i = 0; i < n; i++) {
        printf("ops64 %d %ld\n", i, ops64((long)v[i], i % 5));
        printf("ops32 %d %u\n", i, ops32((unsigned)v[i], (int)(v[i] >> 32)));
        printf("ops8 %d %d\n", i, ops8((signed char)v[i], (unsigned char)(v[i] >> 8)));
    }
    printf("volatile %d %d\n", (int)(v[5] * (uint64_t)vz), (int)(v[3] * (uint64_t)vo));
    return 0;
}
