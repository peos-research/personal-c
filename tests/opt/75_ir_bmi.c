/* BMI's one-instruction forms of an and or xor: blsr x & (x - 1), blsmsk
   x ^ (x - 1), blsi x & -x and bzhi x & ((1 << n) - 1), of 32 and 64 bits,
   with x - 1 read elsewhere too (not fused), x from memory, a result
   tested against 0 (blsr's flags: a power of two), the set bits of a mask
   walked (m &= m - 1), bzhi's count masked (Personal C's shifts), a count
   read again after the shift, many values live. The expected output is
   gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
typedef unsigned u32;

__attribute__((noinline)) static u64 blsr(u64 x) { return x & (x - 1); }
__attribute__((noinline)) static u64 blsmsk(u64 x) { return x ^ (x - 1); }
__attribute__((noinline)) static u64 blsi(u64 x) { return x & -x; }
__attribute__((noinline)) static u64 blsi2(u64 x) { return (0 - x) & x; }
__attribute__((noinline)) static u32 blsr32(u32 x) { return x & (x - 1); }
__attribute__((noinline)) static u32 blsmsk32(u32 x) { return (x - 1) ^ x; }
__attribute__((noinline)) static u32 blsi32(u32 x) { return x & -x; }
__attribute__((noinline)) static u64 blsr_add(u64 x) { return x & (x + 0xffffffffffffffffull); }
__attribute__((noinline)) static u32 blsr_mixed(u64 x) { return (u32)x & (u32)(x - 1); }
__attribute__((noinline)) static u64 bzhi(u64 x, unsigned n) { return x & ((1ull << n) - 1); }
__attribute__((noinline)) static u32 bzhi32(u32 x, unsigned n) { return x & ((1u << n) - 1); }
__attribute__((noinline)) static u64 bzhi_masked(u64 x, unsigned n) { return x & ((1ull << (n & 63)) - 1); }
__attribute__((noinline)) static u64 bzhi_again(u64 x, unsigned n, u64 *o) { *o = n * 3; return ((1ull << n) - 1) & x; }

/* x - 1 read again: not fused */
__attribute__((noinline)) static u64 twice(u64 x, u64 *o)
{
    u64 t = x - 1;
    *o = t;
    return x & t;
}

/* from memory, into memory */
__attribute__((noinline)) static void mem(u64 *p, u32 *q)
{
    p[1] = p[0] & (p[0] - 1);
    p[2] = p[0] ^ (p[0] - 1);
    p[3] = p[0] & -p[0];
    q[1] = q[0] & (q[0] - 1);
}

__attribute__((noinline)) static int pow2(u64 x) { return x && (x & (x - 1)) == 0; }
__attribute__((noinline)) static int pow2_32(u32 x) { return (x & (x - 1)) != 0; }
__attribute__((noinline)) static int branch(u64 x)
{
    if ((x & (x - 1)) == 0)
        return 1;
    if ((x ^ (x - 1)) == 0)
        return 2;
    return 3;
}

/* the set bits of a mask walked */
__attribute__((noinline)) static int bits(u64 m)
{
    int n = 0, s = 0;
    while (m) {
        s += __builtin_ctzll(m) * ++n;
        m &= m - 1;
    }
    return s;
}

/* many values live across the forms */
__attribute__((noinline)) static u64 pressure(const u64 *p, unsigned n)
{
    u64 a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7];
    u64 r = 0;
    for (unsigned i = 0; i < n; i++) {
        a = (a & (a - 1)) + b;
        b = (b ^ (b - 1)) + c;
        c = (c & -c) + d;
        d = (d & ((1ull << (i & 63)) - 1)) + e;
        e = e * 7 + f;
        f = f + (g & (g - 1));
        g = g * 3 + h;
        h = h ^ (a & (h - 1));
        r ^= a + b + c + d + e + f + g + h;
    }
    return r;
}

int main(void)
{
    static const u64 xs[] = { 0, 1, 2, 3, 0x80, 0x8000000000000000ull, 0xffffffffffffffffull, 0x123456789abcdef0ull,
                              0x100000000ull, 0xffffffffull, 0x80000000ull, 0x7fffffff00000000ull };
    u64 sum = 0, o = 0;
    unsigned i, n;
    for (i = 0; i < sizeof xs / sizeof xs[0]; i++) {
        u64 x = xs[i];
        printf("%llx %llx %llx %llx %x %x %x %llx %x %d %d %d %d\n", blsr(x), blsmsk(x), blsi(x), blsi2(x),
               blsr32((u32)x), blsmsk32((u32)x), blsi32((u32)x), blsr_add(x), blsr_mixed(x), pow2(x),
               pow2_32((u32)x), branch(x), bits(x));
        for (n = 0; n < 64; n++) {
            sum = sum * 31 + bzhi(x, n) + bzhi_masked(x, n) + bzhi_again(x, n, &o) + o;
            if (n < 32)
                sum = sum * 31 + bzhi32((u32)x, n);
        }
        sum += bzhi_masked(x, 64) + bzhi_masked(x, 100);
        sum = sum * 31 + twice(x, &o) + o;
    }
    printf("bzhi %llx\n", sum);
    {
        u64 p[4] = { 0xf0f0ull, 0, 0, 0 };
        u32 q[2] = { 0x300u, 0 };
        mem(p, q);
        printf("mem %llx %llx %llx %x\n", p[1], p[2], p[3], q[1]);
    }
    {
        u64 p[8] = { 0x1234, 0x5678, 0x9abc, 0xdef0, 0x1111, 0x2222, 0x3333, 0x4444 };
        printf("pressure %llx\n", pressure(p, 100));
    }
    return 0;
}
