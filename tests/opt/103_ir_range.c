/* Comparisons a guard above them or their operands' making decides
   (irrange, ir_range: ranges and "a + k <= b"): a masked index, a
   remainder, a byte, a shift, a quotient, an equality, a loop's counter,
   a guard on a difference (Personal C's `len - pos < 4 || pos > len`),
   the signed counter of an int loop below a length, and the near misses
   each rule must leave alone: a sum that wrapped, a 32-bit fact about a
   64-bit value, a signed fact about a value that may be negative, a guard
   on another value, a fact from a block with two ways in, a value made
   again after the guard, a difference without its other half, a constant
   added that is a subtraction. Each check calls fail(), which prints; the
   inputs make every near miss fail. The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
typedef long long i64;
typedef unsigned u32;

#define NI __attribute__((noinline)) static

static int fails;
NI void fail(int line) { fails++; printf("fail %d\n", line); }
#define CHECK(c) do { if (!(c)) fail(__LINE__); } while (0)

static const unsigned char tab16[16] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16 };
static unsigned char tab256[256];

/* ranges: decided */
NI int mask(u32 v) { CHECK((v & 15) < 16); return tab16[v & 15]; }
NI int rem(u32 v) { CHECK(v % 16 < 16); return tab16[v % 16]; }
NI int byte(unsigned char v) { CHECK(v < 256); return tab256[v]; }
NI int shr(unsigned char k) { CHECK(k >> 3 < 32); return k >> 3; }
NI int quot(unsigned char k) { CHECK(k / 8 < 32); return k / 8; }
NI int eqf(u64 a) { if (a == 5) { CHECK(a < 6); return 1; } return 0; }
NI u64 counted(void) { u64 t = 0; for (u32 i = 0; i < 100; i++) { CHECK(i < 100); t += i; } return t; }
NI int sel(int c, u32 v) { u32 x = c ? (v & 7) : 3; CHECK(x < 8); return (int)x; }
/* ranges: near misses */
NI int mask_miss(u32 v) { CHECK((v & 31) < 16); return (int)(v & 31); }
NI int rem_miss(u32 v, u32 n) { CHECK(v % n < 16); return (int)(v % n); }

/* relations: decided */
NI u32 be32(const unsigned char *s, u64 n, u64 pos)
{
    if (n - pos < 4 || pos > n)
        return 0;
    CHECK(pos < n);
    CHECK(pos + 1 < n);
    CHECK(pos + 2 < n);
    CHECK(pos + 3 < n);
    return (u32)s[pos] << 24 | (u32)s[pos + 1] << 16 | (u32)s[pos + 2] << 8 | s[pos + 3];
}
NI int guarded(u64 i, u64 n) { if (i < n) { CHECK(i < n); CHECK(i + 1 <= n); return 1; } return 0; }
NI int find0(const unsigned char *s, u64 n)
{
    for (int i = 0; i < (int)n; i++) {
        CHECK((u64)i < n);
        if (s[i] == 0)
            return i;
    }
    return -1;
}
NI int chain(u64 a, u64 b, u64 c) { if (a < b && b <= c) { CHECK(a < c); return 1; } return 0; }
NI int eqrel(u64 a, u64 b) { if (a == b) { CHECK(a <= b); CHECK(b <= a); return 1; } return 0; }
/* relations: near misses */
NI int wrapped(u32 pos, u32 n)        /* pos + 4 may have wrapped */
{
    if (pos + 4 > n)
        return 0;
    CHECK(pos + 1 < n);
    return 1;
}
NI int wide(u64 x)                    /* a 32-bit fact about a 64-bit value */
{
    if ((u32)x < 10) {
        CHECK(x < 10);
        return 1;
    }
    return 0;
}
NI int negative(int i, int n)         /* i may be negative */
{
    if (i < n) {
        CHECK((u32)i < (u32)n);
        return 1;
    }
    return 0;
}
NI int other(u64 a, u64 b, u64 n)     /* a guard on another value */
{
    if (a < n) {
        CHECK(b < n);
        return 1;
    }
    return 0;
}
NI int twoways(int c, u64 a, u64 n)   /* the fact's block has two ways in */
{
    if (c) {
        if (a >= n)
            printf("big\n");
    }
    CHECK(a < n);
    return 1;
}
NI int again(u64 i, u64 n)            /* the value made again after the guard */
{
    if (i < n) {
        i++;
        CHECK(i < n);
        return 1;
    }
    return 0;
}
NI int nohalf(u64 n, u64 pos)         /* n - pos < 4 without pos <= n */
{
    if (n - pos < 4)
        return 0;
    CHECK(pos + 3 < n);
    return 1;
}
NI int minus(u32 x, u32 n)            /* x + 0xffffffff is x - 1 */
{
    if (x < n) {
        CHECK(x + 0xffffffffu < n);
        return 1;
    }
    return 0;
}
NI int narrow(u64 a, u64 n)           /* a 32-bit comparison of 64-bit values */
{
    if ((u32)a < (u32)n) {
        CHECK(a < n);
        return 1;
    }
    return 0;
}

int main(void)
{
    static const unsigned char s[12] = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 1, 2 };
    u64 t = 0;
    u32 v;
    int i;
    for (i = 0; i < 256; i++)
        tab256[i] = (unsigned char)(i * 7);
    for (v = 0; v < 300; v += 7)
        t += (u64)mask(v) + (u64)rem(v * 3) + (u64)byte((unsigned char)v) + (u64)shr((unsigned char)v)
             + (u64)quot((unsigned char)v) + (u64)sel(v & 1, v);
    t += (u64)eqf(5) + (u64)eqf(9) + counted();
    printf("ranges %llu\n", t);
    printf("mask_miss %d\n", mask_miss(17));
    printf("rem_miss %d\n", rem_miss(100, 40));
    t = 0;
    for (i = 0; i < 14; i++)
        t = t * 3 + be32(s, 12, (u64)i);
    t += be32(s, 12, 0xfffffffffffffffeULL) + be32(s, 3, 1);
    printf("be32 %llu\n", t);
    printf("guarded %d %d find0 %d %d chain %d %d eqrel %d %d\n", guarded(3, 9), guarded(9, 3),
           find0(s, 12), find0(s, 5), chain(1, 2, 3), chain(3, 2, 1), eqrel(4, 4), eqrel(4, 5));
    printf("wrapped %d\n", wrapped(0xfffffffeu, 5));
    printf("wide %d\n", wide(0x100000003ULL));
    printf("negative %d\n", negative(-1, 5));
    printf("other %d\n", other(1, 9, 5));
    printf("twoways %d\n", twoways(0, 7, 7));
    printf("again %d\n", again(4, 5));
    printf("nohalf %d\n", nohalf(5, 9));
    printf("minus %d\n", minus(0, 5));
    printf("narrow %d\n", narrow(0x100000001ULL, 5));
    printf("fails %d\n", fails);
    return 0;
}
