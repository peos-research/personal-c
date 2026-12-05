/* -fopt-ir -fopt-irvector: 8- and 16-bit elements (loads widened as they
   are loaded, vpmovzx/vpmovsx; stores of a 32-bit lane's low byte or
   word), 64-bit multiplies (vpmuludq's three products), and the overlap
   check of loads and a store of different widths */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static uint32_t __attribute__((noinline)) sum_u8(const uint8_t *p, int n)
{
    uint32_t s = 0;
    for (int i = 0; i < n; i++)
        s += p[i];
    return s;
}

static int64_t __attribute__((noinline)) sum_s8(const int8_t *p, long n)
{
    int64_t s = 0;
    for (long i = 0; i < n; i++)
        s += p[i] * 3;
    return s;
}

static int32_t __attribute__((noinline)) sum_s16(const int16_t *p, const uint16_t *q, unsigned n)
{
    int32_t s = 0;
    for (unsigned i = 0; i < n; i++)
        s ^= p[i] - q[i];
    return s;
}

static void __attribute__((noinline)) add_u8(uint8_t *d, const uint8_t *a, const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] + b[i];
}

static void __attribute__((noinline)) sat_u8(uint8_t *d, const int32_t *a, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] > 255 ? 255 : a[i] < 0 ? 0 : a[i];
}

static void __attribute__((noinline)) mix_u16(uint16_t *d, const uint16_t *a, int16_t k, long n)
{
    for (long i = 0; i < n; i++)
        d[i] = (uint16_t)(a[i] * k + (a[i] >> 3));
}

static uint64_t __attribute__((noinline)) mul64(const uint64_t *a, const uint64_t *b, long n, uint64_t m)
{
    uint64_t s = 0;
    for (long i = 0; i < n; i++)
        s += a[i] * b[i] + a[i] * m;
    return s;
}

static void __attribute__((noinline)) scale64(int64_t *d, const int32_t *a, long n, int64_t m)
{
    for (long i = 0; i < n; i++)
        d[i] = a[i] * m;
}

static uint64_t hash(const void *p, size_t n)
{
    const unsigned char *b = p;
    uint64_t h = 1469598103934665603ull;
    while (n--)
        h = (h ^ *b++) * 1099511628211ull;
    return h;
}

int main(void)
{
    static uint8_t u8[300], v8[300], w8[300];
    static int16_t s16[150];
    static uint16_t u16[150];
    static int32_t i32[120];
    static uint64_t a64[70], b64[70];
    static int64_t d64[140];
    uint32_t st = 99;
    int i, k;
    for (i = 0; i < 300; i++) {
        st = st * 1103515245 + 12345;
        u8[i] = (uint8_t)(st >> 16), v8[i] = (uint8_t)(st >> 8);
    }
    for (i = 0; i < 150; i++)
        s16[i] = (int16_t)(i * 433 - 30000), u16[i] = (uint16_t)(i * 977);
    for (i = 0; i < 120; i++)
        i32[i] = i * 7 - 300;
    for (i = 0; i < 70; i++)
        a64[i] = 0x9e3779b97f4a7c15ull * (i + 1), b64[i] = 0xbf58476d1ce4e5b9ull ^ (uint64_t)i << 40;
    printf("%u %u %lld %lld %d %d\n", sum_u8(u8, 300), sum_u8(u8 + 1, 37), (long long)sum_s8((int8_t *)v8, 300),
           (long long)sum_s8((int8_t *)v8, 5), sum_s16(s16, u16, 150), sum_s16(s16 + 3, u16, 61));
    add_u8(w8, u8, v8, 300);
    sat_u8(w8 + 10, i32, 120);
    printf("%llx\n", (unsigned long long)hash(w8, sizeof w8));
    /* d = a + k bytes, -40..40 */
    for (k = -40; k <= 40; k += 3) {
        memcpy(w8, u8, sizeof w8);
        add_u8(w8 + 100, w8 + 100 + k, v8, 90);
        printf("%llx ", (unsigned long long)hash(w8, sizeof w8) & 0xffff);
    }
    printf("\n");
    mix_u16(u16 + 1, u16, -7, 120);
    mix_u16(u16 + 20, u16 + 23, 9, 100);
    printf("%llx\n", (unsigned long long)hash(u16, sizeof u16));
    printf("%llx %llx\n", (unsigned long long)mul64(a64, b64, 70, 0x123456789abcdefull),
           (unsigned long long)mul64(a64 + 1, a64, 9, 7));
    /* 32-bit loads, a 64-bit store over them: every distance */
    for (k = -12; k <= 12; k++) {
        memset(d64, 0, sizeof d64);
        memcpy(d64 + 30, i32, sizeof i32);
        scale64(d64 + 30 + k, (int32_t *)(d64 + 30), 50, -3);
        printf("%llx ", (unsigned long long)hash(d64, sizeof d64) & 0xffff);
    }
    printf("\n");
    return 0;
}
