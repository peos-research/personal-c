/* The IR's vector loops in lanes of 8 and 16 bits (IR.7): bytes and
   shorts computed in int and stored narrow, each operation in lanes of the
   store's width where that gives the same bits: + - * & | ^, shifts by
   constants (bytes as words, masked), comparisons of values known to fit
   (zero- and sign-extended loads, constants as int's 32 bits), selects,
   a > b ? a - b : 0 (psubus), a + b > K ? K : a + b (paddus), minimum and
   maximum, signed and unsigned; loops that may not be so (a shift right
   of a sum, a comparison of a sum) kept right. Every count from 0 to 70
   and more (rounds of 32 and 16, the round of half, the scalar rest),
   stores over their own loads at small distances. The expected output is
   gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef uint8_t u8;
typedef int8_t s8;
typedef uint16_t u16;
typedef int16_t s16;

__attribute__((noinline)) static void subus(u8 *restrict d, const u8 *restrict s, int n) { for (int i = 0; i < n; i++) d[i] = s[i] > 128 ? s[i] - 128 : 0; }
__attribute__((noinline)) static void subus_ge(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? 0 : a[i] - b[i]; }
__attribute__((noinline)) static void subus16(u16 *d, const u16 *a, const u16 *b, int n) { for (int i = 0; i < n; i++) { int x = a[i] - b[i]; d[i] = x < 0 ? 0 : x; } }
__attribute__((noinline)) static void addus(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) { int x = a[i] + b[i]; d[i] = x > 255 ? 255 : x; } }
__attribute__((noinline)) static void addus16(u16 *d, const u16 *a, unsigned n) { for (unsigned i = 0; i < n; i++) { unsigned x = a[i] + 1000u; d[i] = x < 65535 ? x : 65535; } }
__attribute__((noinline)) static void notaddus(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) { int x = a[i] + b[i]; d[i] = x > 254 ? 254 : x; } }
__attribute__((noinline)) static void minu(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? a[i] : b[i]; }
__attribute__((noinline)) static void maxs(s8 *d, const s8 *a, const s8 *b, long n) { for (long i = 0; i < n; i++) d[i] = a[i] >= b[i] ? a[i] : b[i]; }
__attribute__((noinline)) static void clamp16(s16 *d, const s16 *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < -7 ? -7 : a[i] > 1000 ? 1000 : a[i]; }
__attribute__((noinline)) static void mixs(s8 *d, const s8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? a[i] : b[i]; }
__attribute__((noinline)) static void arith(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = ((a[i] + b[i] * 3) ^ (a[i] & 0x5a)) | 3; }
__attribute__((noinline)) static void shifts8(u8 *d, const u8 *a, int n) { for (int i = 0; i < n; i++) d[i] = (u8)(a[i] << 3) + (a[i] >> 5); }
__attribute__((noinline)) static void shifts16(u16 *d, const u16 *a, int n) { for (int i = 0; i < n; i++) d[i] = (a[i] >> 3) + (a[i] << 2); }
__attribute__((noinline)) static void sar16(s16 *d, const s16 *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] >> 3; }
__attribute__((noinline)) static void mul16(u16 *d, const u16 *a, const u16 *b, int n) { for (int i = 0; i < n; i++) d[i] = (unsigned)a[i] * b[i] + 7; }
__attribute__((noinline)) static void sumshr(u16 *d, const u16 *a, const u16 *b, int n) { for (int i = 0; i < n; i++) d[i] = ((unsigned)a[i] * b[i] + 7) >> 3; }
__attribute__((noinline)) static void widen(u16 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * 3 + b[i]; }
__attribute__((noinline)) static void sabs(s16 *d, const s8 *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] > 0 ? a[i] : -a[i]; }
__attribute__((noinline)) static void flags(u8 *d, const u8 *a, int n) { for (int i = 0; i < n; i++) d[i] = (a[i] == 7) + (a[i] != 200) * 2 + (a[i] >= 100) * 4; }
__attribute__((noinline)) static void wrapcmp(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = (u8)(a[i] + b[i]) > a[i] ? 1 : 2; }
__attribute__((noinline)) static void sumcmp(u8 *d, const u8 *a, const u8 *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] + b[i] > 200 ? a[i] : b[i]; }
__attribute__((noinline)) static void negk(s16 *d, const s16 *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] > -300 ? a[i] : -300; }
__attribute__((noinline)) static void param(u8 *d, const u8 *a, u8 k, int n) { for (int i = 0; i < n; i++) d[i] = (a[i] ^ k) + k; }

#define N 600
static u8 A[N], B[N], D[N];
static u16 A16[N], B16[N], D16[N];
static uint64_t h;

static void mix(void)
{
    for (int i = 0; i < N; i++)
        h = (h ^ D[i]) * 0x100000001b3ULL, h = (h ^ D16[i]) * 0x100000001b3ULL;
}

static void reset(int n)
{
    for (int i = 0; i < N; i++) {
        A[i] = (u8)(i * 37 + n), B[i] = (u8)(i * i + 3 * n), D[i] = (u8)i;
        A16[i] = (u16)(i * 997 + n * 3), B16[i] = (u16)((i * i * 13) ^ n), D16[i] = (u16)i;
    }
}

int main(void)
{
    static const int ns[] = { 0, 1, 2, 7, 8, 9, 15, 16, 17, 23, 31, 32, 33, 47, 48, 49, 63, 64, 65, 70, 100, 257, 513 };
    for (unsigned j = 0; j < sizeof ns / sizeof ns[0]; j++) {
        int n = ns[j];
        h = 0;
        reset(n); subus(D, A, n); mix();
        reset(n); subus_ge(D, A, B, n); mix();
        reset(n); subus16(D16, A16, B16, n); mix();
        reset(n); addus(D, A, B, n); mix();
        reset(n); addus16(D16, A16, (unsigned)n); mix();
        reset(n); notaddus(D, A, B, n); mix();
        reset(n); minu(D, A, B, n); mix();
        reset(n); maxs((s8 *)D, (s8 *)A, (s8 *)B, n); mix();
        reset(n); clamp16((s16 *)D16, (s16 *)A16, n); mix();
        reset(n); mixs((s8 *)D, (s8 *)A, B, n); mix();
        reset(n); arith(D, A, B, n); mix();
        reset(n); shifts8(D, A, n); mix();
        reset(n); shifts16(D16, A16, n); mix();
        reset(n); sar16((s16 *)D16, (s16 *)A16, n); mix();
        reset(n); mul16(D16, A16, B16, n); mix();
        reset(n); sumshr(D16, A16, B16, n); mix();
        reset(n); widen(D16, A, B, n); mix();
        reset(n); sabs((s16 *)D16, (s8 *)A, n); mix();
        reset(n); flags(D, A, n); mix();
        reset(n); wrapcmp(D, A, B, n); mix();
        reset(n); sumcmp(D, A, B, n); mix();
        reset(n); negk((s16 *)D16, (s16 *)A16, n); mix();
        reset(n); param(D, A, 200, n); mix();
        /* (over their own loads: the store 1, 3 and 40 bytes on, behind) */
        reset(n); minu(A + 1, A, A + 2, n); arith(A + 3, A, A + 40, n); arith(A, A + 3, A + 1, n);
        shifts16(A16 + 1, A16, n); shifts16(A16, A16 + 5, n);
        for (int i = 0; i < N; i++)
            h = (h ^ A[i] ^ (uint64_t)A16[i] << 8) * 0x100000001b3ULL;
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    return 0;
}
