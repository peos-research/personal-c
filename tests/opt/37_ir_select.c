/* IR.12, the lowering's instruction choice: a 32-bit operation takes any
   constant as its immediate (0xfffffffc, 0x80000000); an operation whose
   result lives in a slot keeps its immediate forms (rotates by constants
   with every register taken); multiplies by 3, 5, 9, 2^k, 2^k - 1 and
   2^k + 1 as lea, shl and shl with sub or add, at 32 and 64 bits, values
   that wrap; adjacent loads of 16 and 32 bits combined into one, and
   those that overlap, leave a gap or are big-endian of words left as they
   are. Every result as gcc's. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static volatile uint32_t v32[8] = { 0, 1, 0x7fffffff, 0x80000000u, 0xfffffffcu, 12345, 0xdeadbeefu, 3 };
static volatile uint64_t v64[6] = { 0, 1, 0x7fffffffffffffffull, 0x8000000000000000ull, 0x123456789abcdefull, ~0ull };

static uint32_t ops32(uint32_t x)
{
    uint32_t a = x & 0xfffffffcu, b = x | 0x80000000u, c = x ^ 0xffff0000u, d = x + 0xfffffff0u;
    uint32_t e = x - 0x90000000u;
    return a ^ (b << 1) ^ (c >> 3) ^ d ^ e ^ (x < 0xfffffff0u) ^ ((x == 0x80000000u) << 9);
}

#define M32(k) (x * (uint32_t)(k))
static uint32_t mul32(uint32_t x)
{
    return M32(2) ^ M32(3) ^ M32(4) ^ M32(5) ^ M32(7) ^ M32(8) ^ M32(9) ^ M32(15) ^ M32(16) ^ M32(17)
        ^ M32(31) ^ M32(33) ^ M32(63) ^ M32(65) ^ M32(1023) ^ M32(1025) ^ M32(0x40000000) ^ M32(0x7fffffff)
        ^ M32(0x80000001u) ^ M32(0xffffffffu) ^ M32(10) ^ M32(100);
}

#define M64(k) (x * (uint64_t)(k))
static uint64_t mul64(uint64_t x)
{
    return M64(2) ^ M64(3) ^ M64(5) ^ M64(7) ^ M64(9) ^ M64(15) ^ M64(17) ^ M64(31) ^ M64(33) ^ M64(127)
        ^ M64(129) ^ M64(0x40000000) ^ M64(0x7fffffff) ^ M64(0x80000001ull) ^ M64(0xffffffffull)
        ^ M64(0x100000001ull) ^ M64(-1LL) ^ M64(1000003);
}

static int64_t muls(int64_t x)
{
    int32_t y = (int32_t)x;
    return x * 31 + x * -3 + (int64_t)(y * 31) + (int64_t)(y * 9) + (int64_t)(y * -9);
}

/* sixteen words live at once: some of them live in slots */
static uint32_t rot(uint32_t s[16], int rounds)
{
#define R(x, n) ((x) << (n) | (x) >> (32 - (n)))
#define Q(a, b, c, d) a += b; d = R(d ^ a, 16); c += d; b = R(b ^ c, 12); a += b; d = R(d ^ a, 8); c += d; b = R(b ^ c, 7)
    uint32_t x0 = s[0], x1 = s[1], x2 = s[2], x3 = s[3], x4 = s[4], x5 = s[5], x6 = s[6], x7 = s[7];
    uint32_t x8 = s[8], x9 = s[9], x10 = s[10], x11 = s[11], x12 = s[12], x13 = s[13], x14 = s[14], x15 = s[15];
    for (int i = 0; i < rounds; i++) {
        Q(x0, x4, x8, x12); Q(x1, x5, x9, x13); Q(x2, x6, x10, x14); Q(x3, x7, x11, x15);
        Q(x0, x5, x10, x15); Q(x1, x6, x11, x12); Q(x2, x7, x8, x13); Q(x3, x4, x9, x14);
        x0 &= 0xfffffffeu, x15 |= 0x80000001u, x7 ^= 0xffffff00u;
    }
    return x0 ^ x1 ^ x2 ^ x3 ^ x4 ^ x5 ^ x6 ^ x7 ^ x8 ^ x9 ^ x10 ^ x11 ^ x12 ^ x13 ^ x14 ^ x15;
}

static uint32_t ld32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }
static uint16_t ld16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }

static uint64_t loads(const uint8_t *p)
{
    uint64_t a = ld32(p) | (uint64_t)ld32(p + 4) << 32;                     /* one 64-bit load */
    uint64_t b = (uint64_t)ld32(p + 4) << 32 | ld32(p);                     /* the other order */
    uint32_t c = ld16(p + 1) | (uint32_t)ld16(p + 3) << 16;                 /* 16-bit halves, unaligned */
    uint64_t d = ld16(p) | (uint64_t)ld16(p + 2) << 16 | (uint64_t)ld32(p + 4) << 32; /* 16, 16, 32 */
    uint64_t e = ld32(p) | (uint64_t)ld32(p + 2) << 32;                     /* overlap: not one load */
    uint64_t f = ld32(p) | (uint64_t)ld32(p + 5) << 32;                     /* a gap: not one load */
    uint32_t g = (uint32_t)ld16(p) << 16 | ld16(p + 2);                     /* words swapped: not one load */
    uint64_t h = ld32(p) | (uint64_t)p[4] << 32 | (uint64_t)p[5] << 40 | (uint64_t)ld16(p + 6) << 48;
    return a ^ b * 3 ^ c ^ d * 5 ^ e * 7 ^ f * 11 ^ g * 13 ^ h * 17;
}

int main(void)
{
    uint8_t buf[16];
    uint32_t s[16];
    for (int i = 0; i < 16; i++)
        buf[i] = (uint8_t)(i * 37 + 11), s[i] = 0x9e3779b9u * (uint32_t)(i + 1);
    for (int i = 0; i < 8; i++)
        printf("ops32 %08x mul32 %08x\n", ops32(v32[i]), mul32(v32[i]));
    for (int i = 0; i < 6; i++)
        printf("mul64 %016llx muls %lld\n", (unsigned long long)mul64(v64[i]), (long long)muls((int64_t)(v64[i] & 0xffff) - 30000));
    printf("rot %08x %08x\n", rot(s, 1), rot(s, 10));
    for (int i = 0; i < 8; i++)
        printf("loads %d %016llx\n", i, (unsigned long long)loads(buf + i));
    return 0;
}
