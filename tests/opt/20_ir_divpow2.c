/* OPTI_IR: division and remainder by powers of two, which the IR makes
   shifts and masks (peccir.c ir_divpow2): signed and unsigned, 32 and 64
   bits, every edge value, divisors 1 to 2^62. The expected output is
   gcc's (-O0). */
#include <stdio.h>
#include <stdint.h>
#include <limits.h>

static volatile int64_t vals64[] = { 0, 1, -1, 2, -2, 3, -3, 7, -7, 8, -8, 9, -9, 1000, -1000,
    INT64_MAX, INT64_MIN, INT64_MIN + 1, INT64_MAX - 1, 0x7fffffffLL, -0x80000000LL, 123456789012345LL };
static volatile int32_t vals32[] = { 0, 1, -1, 2, -2, 3, -3, 7, -7, 8, -8, 9, -9, 1000, -1000,
    INT32_MAX, INT32_MIN, INT32_MIN + 1, INT32_MAX - 1, 65535, -65536 };

#define D32(k) h = h * 31 + (uint32_t)(x / (1 << k)) + (uint32_t)(x % (1 << k)) * 7 \
    + (uint32_t)((uint32_t)x / (1u << k)) * 13 + (uint32_t)((uint32_t)x % (1u << k)) * 17;
#define D64(k) h = h * 31 + (uint64_t)(y / (1LL << k)) + (uint64_t)(y % (1LL << k)) * 7 \
    + (uint64_t)((uint64_t)y / (1ULL << k)) * 13 + (uint64_t)((uint64_t)y % (1ULL << k)) * 17;

int main(void)
{
    uint64_t h = 0;
    unsigned i;
    for (i = 0; i < sizeof vals32 / sizeof *vals32; i++) {
        int32_t x = vals32[i];
        D32(0) D32(1) D32(2) D32(3) D32(4) D32(7) D32(8) D32(15) D32(16) D32(30)
        h = h * 31 + (uint32_t)((uint32_t)x / 0x80000000u) + (uint32_t)((uint32_t)x % 0x80000000u);
    }
    for (i = 0; i < sizeof vals64 / sizeof *vals64; i++) {
        int64_t y = vals64[i];
        D64(0) D64(1) D64(2) D64(3) D64(5) D64(31) D64(32) D64(33) D64(62)
        h = h * 31 + (uint64_t)y / 0x8000000000000000ULL + (uint64_t)y % 0x8000000000000000ULL;
    }
    printf("%llu\n", (unsigned long long)h);
    return 0;
}
