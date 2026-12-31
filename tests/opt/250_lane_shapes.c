/* Loops for the vectorizers: halves of 64 bits, places written in the other direction, a frame's array from an
 * offset, rotates of 16 bits, saturation. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t i8; typedef int16_t i16; typedef int32_t i32; typedef int64_t i64;
#define N __attribute__((noinline))
#define M 300
static u8 b0[M], b1[M]; static u16 h0[M], h1[M]; static i32 w0[M], w1[M]; static u32 v0[M], v1[M], v2[M], v3[M];
static i64 q0[M], q1[M]; static float f0[M]; static double d0[M];

N static _Noreturn void stop(void) { for (;;) ; }
N static i32 half_if(int n) { u32 s = 0; for (int i = 0; i < n; i++) if (w0[i] > 0) s += (i32)q0[i]; return s; }
N static u32 half_hi_if(int n) { u32 s = 0; for (int i = 0; i < n; i++) if (w0[i] > 0) s += (u32)(q0[i] >> 32); return s; }
N static void half_st_if(int n) { for (int i = 0; i < n; i++) if (w0[i] > 0) v0[i] = (u32)((u64)q0[i] >> 32) ^ v1[i]; }
N static void half_and_if(int n) { for (int i = 0; i < n; i++) if (w0[i] > 0 && v1[i] > 9) v0[i] = (u32)q0[i] + (u32)(q0[i] >> 32); }
N static void turned8(int n) { for (int i = 0; i < n; i++) if (q1[i] > 5) b0[n - 1 - i] = (u8)q1[i]; }
N static void turned16(int n) { for (int i = 0; i < n; i++) if (q1[i] > 5) h0[n - 1 - i] = (u16)q1[i]; }
N static void turned8d(int n) { for (int i = 0; i < n; i++) if (w1[i] > 5) b0[n - 1 - i] = (u8)w1[i]; }
N static void turned32(int n) { for (int i = 0; i < n; i++) if (q1[i] > 5) w0[n - 1 - i] = (i32)q1[i]; }
N static i64 offset1(int n, int x) { i32 t[400]; memset(t, 3, sizeof t); for (int i = 0; i < n; i++) t[i + x] = w0[i] + 7; u64 s = 0; for (int i = 0; i < 400; i++) s = s * 3 + t[i]; return s; }
N static i64 offset2(int n, int x, int y) { i32 t[400]; memset(t, 3, sizeof t); for (int i = 0; i < n; i++) t[i + x + y] = w0[i] ^ 7; u64 s = 0; for (int i = 0; i < 400; i++) s = s * 3 + t[i]; return s; }
N static i64 offset3(i64 n, i64 x, i64 y) { i32 t[400]; memset(t, 3, sizeof t); for (i64 i = 0; i < n; i++) t[i + x * 3 + y] = w0[i] ^ 5; u64 s = 0; for (int i = 0; i < 400; i++) s = s * 3 + t[i]; return s; }
N static i64 offset4(i64 n, i64 x) { u8 t[400]; memset(t, 3, sizeof t); for (i64 i = 0; i < n; i++) t[i + x] = b0[i] ^ 5; u64 s = 0; for (int i = 0; i < 400; i++) s = s * 3 + t[i]; return s; }
N static void from_u(int m, int n) { for (int i = m; i < n; i++) v0[(unsigned)i] = v1[(unsigned)i] * 3; }
N static void rot16a(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_rotateleft16(h1[i], 5); }
N static void rot16b(int n) { for (int i = 0; i < n; i++) h0[i] = (u16)(h1[i] << 3 | h1[i] >> 13); }
N static void rot16c(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_bswap16(h1[i]); }
N static void rot16d(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_rotateright16(h1[i], 5); }
N static u64 sel_wide(int n) { u64 s = 0; for (int i = 0; i < n; i++) s += (u64)(u32)(w0[i] > 3 ? (u32)q0[i] : (u32)q1[i]); return s; }
N static u64 sel_wide2(int n) { u64 s = 0; for (int i = 0; i < n; i++) { u32 a = (u32)q0[i], b = (u32)q1[i]; s += a > 77 ? a : b; } return s; }
N static void sel_wide3(int n) { for (int i = 0; i < n; i++) q0[i] = (u64)(u32)(w0[i] > 3 ? (u32)q0[i] : (u32)q1[i]); }
N static int test0(int n) { int c = 0; for (int i = 0; i < n; i++) { u32 x = v0[i] & v1[i]; if (x) c += 3; } return c; }
N static void test1(int n) { for (int i = 0; i < n; i++) { u32 x = v0[i] & v1[i]; if (!x) v2[i] = 5; } }
N static void test3(int n) { for (int i = 0; i < n; i++) { u64 x = q0[i] & q1[i]; q0[i] = x ? 5 : q1[i]; } }
N static void test4(int n) { for (int i = 0; i < n; i++) if (b0[i] & 4) b1[i] = 9; }
N static i32 bound1(i64 n) { u32 s = 0; for (i64 i = 0; i < n; i++) { if ((u64)i >= 290) stop(); s += w0[i]; } return s; }
N static i32 bound2(u64 n) { u32 s = 0; for (u64 i = 0; i < n; i++) { if (i >= 290) stop(); s ^= w0[i]; } return s; }
N static i32 bound3(u64 n, u64 m) { u32 s = 0; for (u64 i = 0; i < n; i++) { if (i >= m) stop(); if (i + 3 >= 299) stop(); s += w0[i] ^ w1[i + 3]; } return s; }
N static u32 bytes(int n) { u32 s = 0; for (int i = 0; i < n; i++) { b0[i] += b1[i]; s += 1u << (b0[i] & 31); } return s; }
N static u32 bytes2(int n) { u32 s = 0; for (int i = 0; i < n; i++) { h0[i] ^= h1[i]; s += h0[i] >> 3; } return s; }
N static u32 bytes3(int n) { u32 s = 0; for (int i = 0; i < n; i++) { u8 x = b0[i] + b1[i]; s += v0[i] >> (u8)(x & 15); } return s; }
N static void satadd(int n) { for (int i = 0; i < n; i++) { int x = b0[i] + b1[i]; b0[i] = x > 255 ? 255 : x; } }
N static void satadd2(int n) { for (int i = 0; i < n; i++) { u8 x = b0[i] + b1[i]; b0[i] = x < b0[i] ? 255 : x; } }
N static void satsub(int n) { for (int i = 0; i < n; i++) b0[i] = b0[i] > b1[i] ? b0[i] - b1[i] : 0; }
N static void satadd16(int n) { for (int i = 0; i < n; i++) { int x = h0[i] + h1[i]; h0[i] = x > 65535 ? 65535 : x; } }

static u64 hash(void)
{
    u64 h = 1;
#define H(a) for (size_t i = 0; i < sizeof a; i++) h = h * 0x100000001b3ull ^ ((u8 *)a)[i]
    H(b0); H(b1); H(h0); H(h1); H(w0); H(w1); H(v0); H(v1); H(v2); H(v3); H(q0); H(q1);
    return h;
}
static u32 seed;
static u32 rnd(void) { seed = seed * 1103515245 + 12345; return seed >> 12; }
static void fill(void)
{
    seed = 12345;
    for (int i = 0; i < M; i++) {
#define R rnd()
        b0[i] = R, b1[i] = R, h0[i] = R, h1[i] = R, w0[i] = (i32)R - 500000, w1[i] = (i32)R - 500000;
        v0[i] = R & R & R & R, v1[i] = R & R & R & R, v2[i] = R, v3[i] = R * 4099, q0[i] = (i64)R * 77777 - 9999999999, q1[i] = (i64)R * 7777 - 999999999;
    }
}
#define DO(x) fill(), x, printf("%s %d %016llx\n", #x, n, (unsigned long long)hash())
#define VAL(x) fill(), printf("%s %d %lld ", #x, n, (long long)(x)), printf("%016llx\n", (unsigned long long)hash())
int main(void)
{
    static const int counts[] = { 0, 1, 3, 7, 16, 31, 62, 150, 270 };
    for (int k = 0; k < 9; k++) {
        int n = counts[k];
        VAL(half_if(n)); VAL(half_hi_if(n)); DO(half_st_if(n)); DO(half_and_if(n)); DO(turned8(n)); DO(turned16(n)); DO(turned8d(n)); DO(turned32(n));
        VAL(offset1(n, 5)); VAL(offset2(n, 6, 7)); VAL(offset3(n, 4, 9)); VAL(offset4(n, 11));
        DO(from_u(2, n)); DO(rot16a(n)); DO(rot16b(n)); DO(rot16c(n)); DO(rot16d(n));
        VAL(sel_wide(n)); VAL(sel_wide2(n)); DO(sel_wide3(n)); VAL(test0(n)); DO(test1(n)); DO(test3(n)); DO(test4(n));
        VAL(bound1(n)); VAL(bound2(n)); VAL(bound3(n, 298)); VAL(bytes(n)); VAL(bytes2(n)); VAL(bytes3(n));
        DO(satadd(n)); DO(satadd2(n)); DO(satsub(n)); DO(satadd16(n));
    }
    return 0;
}
