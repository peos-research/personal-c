/* __builtin_bswap16, bswap32 and bswap64 as instructions (bswap, movbe
   where a load or a store is swapped, rev on arm64), of variables, of
   constants (folded, also in a static initializer and a case label), of
   wider and signed arguments (converted first), a big-endian read and
   write through memory, in a loop; their types; and clz, ctz, ffs,
   popcount and parity of every width next to them. The expected output
   is gcc's. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

static const uint32_t k32 = __builtin_bswap32(0x11223344u);
static const uint64_t k64 = __builtin_bswap64(0x0102030405060708ull);
static const uint16_t k16 = __builtin_bswap16(0xa1b2);

__attribute__((noinline)) static uint16_t sw16(uint16_t x) { return __builtin_bswap16(x); }
__attribute__((noinline)) static uint32_t sw32(uint32_t x) { return __builtin_bswap32(x); }
__attribute__((noinline)) static uint64_t sw64(uint64_t x) { return __builtin_bswap64(x); }
/* an int and a signed char: converted to the parameter's type first */
__attribute__((noinline)) static int sw16i(int x) { return __builtin_bswap16(x); }
__attribute__((noinline)) static long sw32s(signed char c) { return __builtin_bswap32(c); }

__attribute__((noinline)) static uint32_t be32(const unsigned char *p)
{
    uint32_t v;
    memcpy(&v, p, 4);
    return __builtin_bswap32(v);
}
__attribute__((noinline)) static uint64_t be64(const unsigned char *p)
{
    uint64_t v;
    memcpy(&v, p, 8);
    return __builtin_bswap64(v);
}
__attribute__((noinline)) static uint16_t be16(const unsigned char *p)
{
    uint16_t v;
    memcpy(&v, p, 2);
    return __builtin_bswap16(v);
}
__attribute__((noinline)) static void stbe64(unsigned char *p, uint64_t v)
{
    v = __builtin_bswap64(v);
    memcpy(p, &v, 8);
}
__attribute__((noinline)) static void stbe32(unsigned char *p, uint32_t v)
{
    v = __builtin_bswap32(v);
    memcpy(p, &v, 4);
}
/* a swapped load read again: not one movbe */
__attribute__((noinline)) static uint64_t twice(const uint32_t *p)
{
    uint32_t v = *p;
    return (uint64_t)__builtin_bswap32(v) << 32 | v;
}
/* the swap of a value whose register the store's address uses */
__attribute__((noinline)) static void stidx(uint32_t *a, uint32_t i)
{
    a[i & 7] = __builtin_bswap32(i);
}
__attribute__((noinline)) static uint64_t sum(const uint32_t *a, int n)
{
    uint64_t s = 0;
    for (int i = 0; i < n; i++)
        s += __builtin_bswap32(a[i]) ^ __builtin_bswap16((uint16_t)a[i]);
    return s;
}

/* the swaps of many values against shifts, every width, through memory too */
__attribute__((noinline)) static unsigned many(void)
{
    uint64_t s = 0x9e3779b97f4a7c15ull, sum = 0;
    unsigned bad = 0, i;
    unsigned char m[8];
    for (i = 0; i < 20000; i++) {
        uint64_t r = 0, x;
        int k;
        s ^= s << 13, s ^= s >> 7, s ^= s << 17;
        x = s;
        for (k = 0; k < 8; k++)
            r |= (x >> (8 * k) & 0xff) << (56 - 8 * k);
        bad += __builtin_bswap64(x) != r;
        bad += __builtin_bswap32((uint32_t)x) != (uint32_t)(r >> 32);
        bad += __builtin_bswap16((uint16_t)x) != (uint16_t)(r >> 48);
        stbe64(m, x);
        bad += be64(m) != x || be32(m) != (uint32_t)(x >> 32) || be16(m + 6) != (uint16_t)x;
        sum += __builtin_bswap64(x) ^ __builtin_popcountll(x) ^ __builtin_ctzll(x | 1ull << 63);
    }
    return bad + (unsigned)(sum >> 40);
}

static int kind(uint64_t x) { switch (x) { case __builtin_bswap64(1): return 1; case 2: return 2; } return 0; }

static volatile uint64_t vs[] = { 0, 1, 0x80, 0xff00, 0x12345678, 0x80000000u, 0xffffffffu,
                                  0x100000000ull, 0x8000000000000000ull, 0xfedcba9876543210ull, ~0ull };

int main(void)
{
    unsigned char buf[16] = { 0x01, 0x23, 0x45, 0x67, 0x89, 0xab, 0xcd, 0xef, 0xf0, 0x0f, 0x80, 0x7f };
    uint32_t arr[8] = { 0 };
    int i;

    printf("const %08x %016llx %04x\n", k32, (unsigned long long)k64, k16);
    printf("folded %04x %08x %016llx %d\n", __builtin_bswap16(0x1234), __builtin_bswap32(0xdeadbeef),
           (unsigned long long)__builtin_bswap64(0xdeadbeef), __builtin_bswap16(0x8000) == 0x80);
    printf("sizes %d %d %d\n", (int)sizeof(__builtin_bswap16(0)), (int)sizeof(__builtin_bswap32(0)),
           (int)sizeof(__builtin_bswap64(0)));
    printf("types %d %d\n", _Generic(__builtin_bswap64(1), unsigned long: 1, unsigned long long: 2, default: 0),
           _Generic(__builtin_bswap32(1), unsigned int: 1, default: 0));
    for (i = 0; i < (int)(sizeof vs / sizeof *vs); i++) {
        uint64_t x = vs[i];
        printf("%d: %04x %08x %016llx | %d %08lx", i, sw16((uint16_t)x), sw32((uint32_t)x),
               (unsigned long long)sw64(x), sw16i((int)x), (unsigned long)sw32s((signed char)x));
        printf(" | %d %d %d %d %d %d", __builtin_popcount((unsigned)x), __builtin_popcountll(x),
               __builtin_parity((unsigned)x), __builtin_parityll(x), __builtin_ffs((int)x), __builtin_ffsll((long long)x));
        if ((uint32_t)x)
            printf(" %d %d", __builtin_clz((unsigned)x), __builtin_ctz((unsigned)x));
        if (x)
            printf(" %d %d %d %d", __builtin_clzll(x), __builtin_ctzll(x), __builtin_clzl(x), __builtin_ctzl(x));
        printf("\n");
    }
    printf("be %08x %016llx %04x %04x\n", be32(buf), (unsigned long long)be64(buf + 1), be16(buf + 9), be16(buf + 10));
    stbe64(buf + 3, 0x1122334455667788ull);
    stbe32(buf + 12, 0xa0b0c0d0u);
    for (i = 0; i < 16; i++)
        printf("%02x", buf[i]);
    printf("\n");
    printf("twice %016llx\n", (unsigned long long)twice((const uint32_t *)(buf + 4)));
    for (i = 0; i < 8; i++)
        stidx(arr, (uint32_t)i * 0x01010101u + 3);
    printf("sum %llu %d %d\n", (unsigned long long)sum(arr, 8), kind(0x0100000000000000ull), kind(2));
    printf("many %u\n", many());
    return 0;
}
