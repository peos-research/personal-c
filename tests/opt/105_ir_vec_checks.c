/* Loops with a check in the body (irvector, xv_chain: Personal C's index
   checks, `idx <u len` on, else a call that does not return): the vector
   loop runs to L = min(n, len - d), the loop as it was (its check in
   place) from there. The check fails in the same round as without the
   vector loop, after the same stores: oob() jumps back to main, which
   prints the round, the index and what was stored. Rounds k before, at
   and after a vector's (8 lanes of 32 bits, 4 of 64) boundary; an offset
   d (s[i + 1], s[i + 3]); a length below d; a start past the length; two
   checks of other lengths; a 32-bit counter; a reduction; loops that must
   stay scalar (a signed counter, an index that is not the counter's).
   The expected output is gcc's. */
#include <setjmp.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned long long u64;

static jmp_buf back;
static u64 at_i, at_len;
__attribute__((noreturn, noinline)) static void oob(u64 i, u64 len)
{
    at_i = i, at_len = len;
    longjmp(back, 1);
}
#define AT(s, len, i) (*((u64)(i) < (u64)(len) ? (void)0 : oob((i), (len)), &(s)[i]))

static uint32_t src[64], dst[64];
static u64 src64[64], dst64[64];

__attribute__((noinline)) static void copy2(uint32_t *d, u64 dlen, const uint32_t *s, u64 slen, u64 from, u64 n)
{
    for (u64 i = from; i < n; i++)
        AT(d, dlen, i) = AT(s, slen, i) * 2 + 1;
}
__attribute__((noinline)) static void next1(uint32_t *d, u64 dlen, const uint32_t *s, u64 slen, u64 n)
{
    for (u64 i = 0; i < n; i++)
        AT(d, dlen, i) = AT(s, slen, i + 1) - AT(s, slen, i);
}
__attribute__((noinline)) static void off3(u64 *d, u64 dlen, const u64 *s, u64 slen, u64 n)
{
    for (u64 i = 0; i < n; i++)
        AT(d, dlen, i) = AT(s, slen, i + 3) ^ 5;
}
__attribute__((noinline)) static uint32_t sum(const uint32_t *s, u64 slen, u64 n)
{
    uint32_t t = 0;
    for (u64 i = 0; i < n; i++)
        t += AT(s, slen, i);
    return t;
}
__attribute__((noinline)) static uint32_t sum32(const uint32_t *s, u64 slen, uint32_t n)
{
    uint32_t t = 0;
    for (uint32_t i = 0; i < n; i++)
        t += AT(s, slen, i);
    return t;
}
__attribute__((noinline)) static void neg32(uint32_t *d, u64 dlen, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++)
        AT(d, dlen, i) = 0u - AT(d, dlen, i);
}
/* (stay scalar: a signed counter; an index that is not the counter's) */
__attribute__((noinline)) static void signedc(uint32_t *d, u64 dlen, long long n)
{
    for (long long i = 0; i < n; i++)
        AT(d, dlen, i) = (uint32_t)i * 3;
}
__attribute__((noinline)) static void twice(uint32_t *d, u64 dlen, u64 n)
{
    for (u64 i = 0; i < n; i++)
        AT(d, dlen, i * 2) = 7;
}

static void reset(void)
{
    for (int k = 0; k < 64; k++)
        src[k] = (uint32_t)(k * k + 3), dst[k] = 0, src64[k] = (u64)k * 0x10001 + 9, dst64[k] = 0;
}
static void show(const char *what, u64 a, u64 b)
{
    u64 h = 0;
    for (int k = 0; k < 64; k++)
        h = h * 31 + dst[k] + dst64[k] * 7;
    printf("%s %llu %llu: ", what, a, b);
    if (at_len != ~0ull)
        printf("stopped at %llu of %llu, ", at_i, at_len);
    printf("%llu\n", h);
}
#define RUN(what, a, b, call) do { reset(); at_len = ~0ull; if (!setjmp(back)) { call; } show(what, a, b); } while (0)

int main(void)
{
    static const u64 lens[] = { 0, 1, 3, 4, 5, 7, 8, 9, 15, 16, 17, 24, 31, 32, 33, 40 };
    for (unsigned j = 0; j < sizeof lens / sizeof lens[0]; j++) {
        u64 L = lens[j];
        RUN("copy2 d", L, 40, copy2(dst, L, src, 64, 0, 40));
        RUN("copy2 s", L, 40, copy2(dst, 64, src, L, 0, 40));
        RUN("copy2 n", L, 64, copy2(dst, 64, src, 64, 0, L));
        RUN("copy2 from", L, 40, copy2(dst, 64, src, 20, L, 40));
        RUN("next1", L, 40, next1(dst, 64, src, L, 40));
        RUN("off3", L, 40, off3(dst64, 64, src64, L, 40));
        RUN("off3 d", L, 40, off3(dst64, L, src64, 64, 40));
        reset();
        at_len = ~0ull;
        if (!setjmp(back))
            printf("sum %llu: %u\n", L, sum(src, L, 40));
        else
            printf("sum %llu: stopped at %llu of %llu\n", L, at_i, at_len);
        at_len = ~0ull;
        if (!setjmp(back))
            printf("sum32 %llu: %u\n", L, sum32(src, L, 37));
        else
            printf("sum32 %llu: stopped at %llu of %llu\n", L, at_i, at_len);
        RUN("neg32", L, 30, neg32(dst, L, 30));
        RUN("signed", L, 30, signedc(dst, L, 30));
        RUN("signed neg", L, 0, signedc(dst, L, -3));
        RUN("twice", L, 20, twice(dst, L, 20));
    }
    return 0;
}
