/* Values in the registers and slots kept over calls, read from there by prefetches, choices and byte swaps. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint64_t u64; typedef uint32_t u32; typedef uint16_t u16; typedef int64_t i64;
typedef u16 __attribute__((may_alias)) a16;
#define N __attribute__((noinline))
static u64 calls;
N static void nothing(void) { calls++; __asm__ volatile("" : : : "memory"); }
N static u64 fetch1(const u8 *a, const u8 *b, const u8 *c, const u8 *d, const u8 *e, int n)
{
    u64 s = 1;
    do {
        nothing();
        __builtin_prefetch(a), __builtin_prefetch(b), __builtin_prefetch(c), __builtin_prefetch(d), __builtin_prefetch(e);
        s = s * 3 + n;
    } while (--n > 0);
    return s + *a + *b + *c + *d + *e;
}
N static u64 choose4(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f)
{
    int p = a < b, q = c == d, r = (i64)e > (i64)f, t = b != c, u = d < 9, v = c > 9;
    nothing();
    u64 s = !p ? a : b, w = !q ? c : d, x = !r ? e : f, y = !t ? f : a;
    nothing();
    s += !u ? w : x, w ^= !v ? y : s, x += !p ? w : y, y ^= !q ? s : x;
    nothing();
    return (s ^ w * 3 ^ x * 5 ^ y * 7) + (!r ? s : w) + (!t ? x : y) * 9;
}
N static u64 choose5(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, int n)
{
    int p = a & 1, q = c >> 1 & 1, r = e & 1, t = b >> 2 & 1, u = d & 1, v = f >> 3 & 1;
    u64 s = 0;
    do {
        nothing();
        s += !p ? a : b; s ^= !q ? c : d; s += !r ? e : f; s ^= !t ? f : a; s += !u ? a : c; s ^= !v ? b : d;
        a += s, b ^= s;
    } while (--n > 0);
    return s;
}
N static u64 swaps(u8 *q, const u16 *r, u64 n, u64 a, u64 b, u64 c)
{
    u64 d = a * 3, e = b * 5, f = c * 7, g = a ^ e, h = b ^ f, i = c + d, j = d + e, k = e ^ f;
    for (u64 z = 0; z < n; z++) {
        a += b, b ^= c, c += d, d ^= e, e += f, f ^= g, g += h, h ^= i, i += j, j ^= k, k += a;
        *(a16 *)(q + z * 2) = __builtin_bswap16((u16)(r[z] + a));
        *(a16 *)(q + z * 2 + 64) = __builtin_bswap16((u16)(r[z] ^ k));
        *(a16 *)(q + a % 5 * 2 + 128) = __builtin_bswap16((u16)(j + k));
        *(a16 *)(q + b % 8 * 2 + 160) = __builtin_bswap16((u16)j);
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21;
}
N static void swaps2(u8 *q, u64 a, u64 b, u64 c, u64 d, u64 e)
{
    u64 f = a * 3 ^ b, g = b * 5 ^ c, h = c * 7 ^ d, i = d * 9 ^ e, j = e * 11 ^ a, k = a + c, l = b + d, m = c + e;
#define P(n, x) *(a16 *)(q + 2 * (n)) = __builtin_bswap16((u16)(x))
    P(0, a), P(1, b), P(2, c), P(3, d), P(4, e), P(5, f), P(6, g), P(7, h), P(8, i), P(9, j), P(10, k), P(11, l), P(12, m);
}
static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
int main(void)
{
    static u8 b[256], t[256]; static u16 s[64];
    for (int i = 0; i < 256; i++) t[i] = i * 77 >> 1;
    for (int i = 0; i < 64; i++) s[i] = i * 1235;
    printf("%llx\n", (unsigned long long)fetch1(t, t + 9, t + 21, t + 33, t + 45, 3));
    for (u64 i = 0; i < 12; i += 3)
        printf("%llx %llx\n", (unsigned long long)choose4(i, 5, i + 1, 7, i * i, 40), (unsigned long long)choose5(i, 5, i + 1, 7, i * i, 40, 3));
    printf("%llx ", (unsigned long long)swaps(b, s, 32, 1, 2, 3)); printf("%llx\n", (unsigned long long)hash(b, sizeof b));
    swaps2(b + 8, 0x1234567, 0x89abcde, 0x7654321, 0xfedcba9, 0x13579bd); printf("%llx\n", (unsigned long long)hash(b, sizeof b));
    return 0;
}
