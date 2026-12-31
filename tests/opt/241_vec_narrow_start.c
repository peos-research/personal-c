/* Sums, ors and xors kept in 8, 16 or 32 bits, in lanes as narrow
 * (x86-64-v4). The start's bits above that width (a sign, or anything) went
 * into the lanes beside the first: a sum from -128 was 3 too small, also of
 * no elements. Each is compared with the same loop on a volatile. */
#include <stdint.h>
#include <stdio.h>

static _Alignas(64) unsigned char g[1280];

#define LOOPS(name, T, U, E, OP)                                                        \
    __attribute__((noinline)) static uint64_t name(long n, uint64_t a)                  \
    {                                                                                   \
        const E *s = (const E *)g;                                                      \
        T z = (T)a;                                                                     \
        for (long i = 0; i < n; i++) z = (T)((U)z OP (U)s[i]);                          \
        return (uint64_t)z;                                                             \
    }                                                                                   \
    __attribute__((noinline)) static uint64_t name##_from(long n)                       \
    {                                                                                   \
        const E *s = (const E *)g;                                                      \
        T z = (T)-120;                                                                  \
        for (long i = n - 1; i >= 0; i--) z = (T)((U)z OP (U)s[i]);                     \
        return (uint64_t)z;                                                             \
    }                                                                                   \
    static uint64_t name##_want(long n, uint64_t a)                                     \
    {                                                                                   \
        const E *s = (const E *)g;                                                      \
        volatile T z = (T)a;                                                            \
        for (long i = 0; i < n; i++) z = (T)((U)z OP (U)s[i]);                          \
        return (uint64_t)z;                                                             \
    }

LOOPS(sum8, int8_t, uint8_t, int32_t, +)
LOOPS(sum8b, int8_t, uint8_t, int8_t, +)
LOOPS(sum8u, uint8_t, uint8_t, int16_t, +)
LOOPS(sum16, int16_t, uint16_t, int16_t, +)
LOOPS(sum16q, int16_t, uint16_t, int64_t, +)
LOOPS(sum32, int32_t, uint32_t, int32_t, +)
LOOPS(less8, int8_t, uint8_t, int8_t, -)
LOOPS(or8, int8_t, uint8_t, int8_t, |)
LOOPS(xor16, int16_t, uint16_t, int16_t, ^)
LOOPS(and8, int8_t, uint8_t, int8_t, &)
LOOPS(mul16, int16_t, uint16_t, int16_t, *)

#define CHECK(name)                                                                     \
    if (name(n, a) != name##_want(n, a) || name##_from(n) != name##_want(n, (uint64_t)-120)) \
        printf(#name " of %d is wrong\n", (int)n)

int main(void)
{
    for (int i = 0; i < 1280; i++)
        g[i] = (unsigned char)(i * 167 >> i % 3);
    for (long n = 0; n < 150; n++) {
        uint64_t a = (uint64_t)n * 0x9e3779b97f4a7c15u ^ 0x8080;
        CHECK(sum8);
        CHECK(sum8b);
        CHECK(sum8u);
        CHECK(sum16);
        CHECK(sum16q);
        CHECK(sum32);
        CHECK(less8);
        CHECK(or8);
        CHECK(xor16);
        CHECK(and8);
        CHECK(mul16);
    }
    printf("done\n");
    return 0;
}
