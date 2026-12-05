/* -fopt-ir with -fopt-vector: reductions made vector loops (IR.7) and the
   scalar loop for what is left: counts from negative to past a multiple
   of the lanes, int and unsigned and long counters, 32- and 64-bit sums,
   ^ | &, a sign-extended element, shifts, a 32-bit product, bswap, the
   counter in the sum, a local array, 64-bit elements */
#include <stdio.h>
#include <stdint.h>

static int32_t a32[64];
static uint32_t u32[64];
static int64_t a64[64];

static long __attribute__((noinline)) sum_sext(const int32_t *a, int n, long r)
{
    long s = 0;
    for (int i = 0; i < n; i++)
        s += a[i] ^ r;
    return s;
}

static uint32_t __attribute__((noinline)) mix32(const uint32_t *a, unsigned n)
{
    uint32_t x = 1, o = 0, d = 0xffffffffu, s = 7;
    for (unsigned i = 0; i < n; i++) {
        x ^= a[i] << 3;
        o |= a[i] >> 5;
        d &= a[i] | 0x10101010u;
        s += a[i] * 2654435761u;
    }
    return x * 3 + o * 5 + d * 7 + s;
}

static uint64_t __attribute__((noinline)) be_sum(const uint8_t *b, int n, uint32_t r)
{
    uint64_t s = 0;
    for (int i = 0; i < n; i++) {
        const uint8_t *p = b + 4 * i;
        s += ((uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]) ^ (uint32_t)i ^ r;
    }
    return s;
}

static int64_t __attribute__((noinline)) sum64(const int64_t *a, long n)
{
    int64_t s = 3;
    for (long i = 0; i < n; i++)
        s += (a[i] >> 2) - i;
    return s;
}

static int __attribute__((noinline)) local(int n)
{
    int32_t t[40];
    int s = 0;
    for (int i = 0; i < 40; i++)
        t[i] = i * i - 7 * i;
    for (int i = 0; i < n && i < 40; i++)
        s += t[i];
    for (int i = 0; i < 40; i++)
        s ^= t[i] << 1;
    return s;
}

int main(void)
{
    uint64_t h = 0;
    for (int i = 0; i < 64; i++) {
        a32[i] = (i * 2654435761u) ^ (i << 20);
        u32[i] = (uint32_t)(i * 40503u + 7) * 2246822519u;
        a64[i] = (int64_t)(i * 0x9e3779b97f4a7c15ull);
    }
    for (int n = -3; n <= 41; n++) {
        h = h * 31 + (uint64_t)sum_sext(a32, n, n * 1000003L);
        h = h * 31 + mix32(u32, n < 0 ? 0 : (unsigned)n);
        h = h * 31 + be_sum((const uint8_t *)u32, n < 0 ? n : n / 2, (uint32_t)n * 77);
        h = h * 31 + (uint64_t)sum64(a64, n);
        h = h * 31 + (uint64_t)local(n);
    }
    printf("%llx\n", (unsigned long long)h);
    return 0;
}
