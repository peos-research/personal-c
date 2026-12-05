/* A shift or rotate of 32 or 64 bits takes its count modulo the width, so
   the mask of a count (Personal C's x << n is x << (n & (w - 1))) gives it
   nothing when every reader of the masked count is such a shift: shl, shr,
   sar, rol and ror at both widths, the count 64 bits, 32 bits or signed,
   a mask with more bits than the width's, two shifts of one count; and the
   masks that must stay: a narrower mask, a count read by something else
   too, a 64-bit shift of a count masked to 5 bits, (1 << n) - 1 under an
   and (bzhi, whose count saturates), a function kept for inlining whose
   count meets bzhi, a constant or a vector loop in its caller. The counts
   0, w - 1, w, w + 1, 255, 2^32 + 1 and more. The expected output is
   gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
typedef long long i64;
typedef unsigned u32;

#define NI __attribute__((noinline)) static

NI u32 shl32(u32 x, u64 n) { return x << (n & 31); }
NI u32 shr32(u32 x, u64 n) { return x >> (n & 31); }
NI int sar32(int x, u64 n) { return x >> (n & 31); }
NI u32 rol32(u32 x, u64 n) { return x << (n & 31) | x >> (-n & 31); }
NI u32 ror32(u32 x, u64 n) { return x >> (n & 31) | x << (-n & 31); }
NI u64 shl64(u64 x, u64 n) { return x << (n & 63); }
NI u64 shr64(u64 x, u64 n) { return x >> (n & 63); }
NI i64 sar64(i64 x, u64 n) { return x >> (n & 63); }
NI u64 rol64(u64 x, u64 n) { return x << (n & 63) | x >> (-n & 63); }
NI u64 ror64(u64 x, u64 n) { return x >> (n & 63) | x << (-n & 63); }
/* the count 32 bits, signed, Personal C's form, more bits than the width's */
NI u32 shl32u(u32 x, u32 n) { return x << (n & 31); }
NI u64 shl64u(u64 x, u32 n) { return x << (n & 63); }
NI i64 sarc(i64 x, int n) { return x >> (n & 63); }
NI u32 pcform(u32 x, u32 n) { return x << (n & (32 - 1)); }
NI u32 wider(u32 x, u64 n) { u64 k = n & 0x3ff; return x << (k & 31); }
/* one count, two shifts */
NI u64 two(u64 x, u64 n) { u64 k = n & 63; return (x << k) ^ (x >> k); }

/* masks that stay */
NI u32 narrow(u32 x, u64 n) { return x << (n & 15); }
NI u32 other(u32 x, u64 n) { u32 k = n & 31; return (x << k) + k; }
NI u64 wide31(u64 x, u64 n) { return x << (n & 31); }
NI u64 shared(u64 x, u64 n) { u64 k = n & 31; return ((u32)x << k) ^ (x << k); }
NI u32 bzhi32(u32 x, u64 n) { return x & ((1u << (n & 31)) - 1); }
NI u64 bzhi64(u64 x, u64 n) { return x & ((1ull << (n & 63)) - 1); }

/* kept for inlining: its count masked again for the callers */
static u32 shv(u32 y, u64 n) { return y << (n & 31); }
static u64 shv64(u64 y, u64 n) { return y >> (n & 63); }
NI u32 via_bzhi(u32 x, u64 n) { return x & (shv(1, n) - 1); }
NI u64 via_bzhi64(u64 x, u64 n) { return x & ((shv64(0x8000000000000000ull, 63 - (n & 63)) << 1) - 1); }
NI u32 via_const(u32 x) { return shv(x, 33) ^ shv(x, 255) ^ shv(x, 0x100000001ull) ^ (u32)shv64(x, 65); }
NI u32 via_var(u32 x, u64 n) { return shv(x, n) + shv(x, n + 1); }
NI void vloop(u32 *o, const u32 *a, const u32 *s, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = a[i] << (s[i] & 31);
}
NI void vloop_in(u32 *o, const u32 *a, const u32 *s, int n)
{
    for (int i = 0; i < n; i++)
        o[i] = shv(a[i], s[i]) + (shv(1, s[i]) - 1);
}

NI u64 mix(u64 x) { return x * 0x9e3779b97f4a7c15ull + 12345; }

int main(void)
{
    static const u64 cnt[] = { 0, 1, 7, 31, 32, 33, 63, 64, 65, 127, 255, 256, 0x100000001ull, 0x8000000000000020ull, ~0ull };
    static const u64 val[] = { 0, 1, 0x80000000u, 0xdeadbeefu, 0x123456789abcdef0ull, 0x8000000000000001ull, ~0ull };
    u64 h = 0;
    int i, j;
    for (i = 0; i < (int)(sizeof cnt / sizeof cnt[0]); i++)
        for (j = 0; j < (int)(sizeof val / sizeof val[0]); j++) {
            u64 n = cnt[i], v = val[j];
            u32 x = (u32)v;
            h = mix(h ^ shl32(x, n)), h = mix(h ^ shr32(x, n)), h = mix(h ^ (u64)(i64)sar32((int)x, n));
            h = mix(h ^ rol32(x, n)), h = mix(h ^ ror32(x, n));
            h = mix(h ^ shl64(v, n)), h = mix(h ^ shr64(v, n)), h = mix(h ^ (u64)sar64((i64)v, n));
            h = mix(h ^ rol64(v, n)), h = mix(h ^ ror64(v, n));
            h = mix(h ^ shl32u(x, (u32)n)), h = mix(h ^ shl64u(v, (u32)n)), h = mix(h ^ (u64)sarc((i64)v, (int)n));
            h = mix(h ^ pcform(x, (u32)n)), h = mix(h ^ wider(x, n)), h = mix(h ^ two(v, n));
            h = mix(h ^ narrow(x, n)), h = mix(h ^ other(x, n)), h = mix(h ^ wide31(v, n)), h = mix(h ^ shared(v, n));
            h = mix(h ^ bzhi32(x, n)), h = mix(h ^ bzhi64(v, n));
            h = mix(h ^ via_bzhi(x, n)), h = mix(h ^ via_bzhi64(v, n)), h = mix(h ^ via_const(x)), h = mix(h ^ via_var(x, n));
        }
    printf("hash %llx\n", h);
    printf("%x %x %x %x %x %x\n", shl32(1, 0), shl32(1, 31), shl32(1, 32), shl32(1, 33), shl32(1, 255), shl32(1, 0x100000001ull));
    printf("%llx %llx %llx %llx %llx %llx\n", shl64(1, 0), shl64(1, 63), shl64(1, 64), shl64(1, 65), shl64(1, 255), shl64(1, 0x100000001ull));
    printf("%x %x %d %d %x %x\n", shr32(0x80000000u, 33), rol32(0x80000001u, 33), sar32(-256, 36), (int)sar64(-256, 68), ror32(3, 65), (u32)ror64(3, 65));
    printf("%x %x %llx %x %x %llx\n", narrow(1, 31), other(1, 33), wide31(1, 63), bzhi32(0xffffffffu, 33), via_bzhi(0xffffffffu, 33), via_bzhi64(~0ull, 65));
    printf("%x %x\n", via_const(1), via_var(1, 31));
    {
        u32 a[37], s[37], o[37], o2[37];
        u64 g = 0;
        for (i = 0; i < 37; i++)
            a[i] = 0x9e3779b9u * (u32)(i + 1), s[i] = (u32)(i * 7 + (i & 1 ? 0xfffffff0u : 0));
        vloop(o, a, s, 37);
        vloop_in(o2, a, s, 37);
        for (i = 0; i < 37; i++)
            g = mix(g ^ o[i]), g = mix(g ^ o2[i]);
        printf("loops %llx %x %x\n", g, o[33], o2[33]);
    }
    return 0;
}
