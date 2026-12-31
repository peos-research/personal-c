/* Loops for the vectorizers: backwards, of mixed widths, with a condition, with a bound that stops. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t i8; typedef int16_t i16; typedef int32_t i32; typedef int64_t i64;
#define N __attribute__((noinline))
#define M 300
static u8 b0[M], b1[M], b2[M]; static u16 h0[M], h1[M]; static i32 w0[M], w1[M], w2[M]; static u32 v0[M], v1[M], v2[M], v3[M];
static i64 q0[M], q1[M]; static float f0[M], f1[M]; static double d0[M], d1[M];

N static _Noreturn void stop(void) { for (;;) ; }
N static void index_u(int n) { for (int i = 0; i < n; i++) v0[(unsigned)i] = v1[(unsigned)i] * 3; }
N static void frame2(int n, int x, int y)
{
    i32 t[3][5][64]; memset(t, 1, sizeof t);
    for (int i = 0; i < n; i++) t[x][y][i] = w0[i] + 7;
    for (int i = 0; i < n; i++) w1[i] += t[x][y][i] ^ t[2][x][i];
}
N static void frame1(int n, int x)
{
    i32 t[5][64]; memset(t, 2, sizeof t);
    for (int i = 0; i < n; i++) t[x][i] = w0[i] - 7;
    for (int i = 0; i < n; i++) w1[i] ^= t[x][i] + t[4][i];
}
N static void rot16(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_rotateleft16(h1[i], 5) + __builtin_rotateleft16(h0[i], 8); }
N static void rot32(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_rotateleft16(h1[i], 11), b0[i] = (u8)__builtin_rotateright16(h1[i], 8); }
N static void neg(int n) { for (int i = 0; i < n; i++) w0[i] = -w1[i], q0[i] = -q1[i]; }
N static i64 pick(int n) { u64 s = 0; for (int i = 0; i < n; i++) s += w0[i] > w1[i] ? w0[i] : w1[i]; return s; }
N static u64 picku(int n) { u64 s = 0; for (int i = 0; i < n; i++) s += w0[i] > 3 ? v0[i] : v1[i]; return s; }
N static void picku2(int n) { for (int i = 0; i < n; i++) q0[i] = w0[i] > 3 ? v0[i] + 1u : v1[i] * 5u; }
N static int test(int n) { int c = 0; for (int i = 0; i < n; i++) if (v0[i] & v1[i]) c++; return c; }
N static void test2(int n) { for (int i = 0; i < n; i++) if (v0[i] & v1[i]) v2[i] = i; }
N static void logic(int n) { for (int i = 0; i < n; i++) v2[i] = (v0[i] & v1[i]) ^ (v0[i] | v3[i]), v3[i] = (v0[i] | v1[i]) & (v3[i] ^ v1[i]); }
N static void logic2(int n) { for (int i = 0; i < n; i++) v2[i] = (v0[i] ^ v1[i]) | (v3[i] & v1[i]); }
N static void wide_mask(int n) { for (int i = 0; i < n; i++) if (b0[i] > 9) d0[i] = d1[i] + 1; }
N static void wide_mask2(int n) { for (int i = 0; i < n; i++) if (b0[i] > 9) q0[i] = q1[i] + 1, w0[i] = 3, b1[i] = 1; }
N static void cvt_up(int n) { for (int i = 0; i < n; i++) b0[i] = b1[i] + 1, d0[i] = f0[i] * 2.0, f1[i] = w0[i], d1[i] = w1[i]; }
N static void cvt_up2(int n) { for (int i = 0; i < n; i++) b0[i] = b1[i] ^ 1, d0[i] = w0[i], d1[i] = q0[i]; }
N static void cvt_down(int n) { for (int i = 0; i < n; i++) b0[i] = b1[i] + 3, f0[i] = (float)d0[i], w0[i] = (int)d1[i], f1[i] = q0[i]; }
N static void cvt_down2(int n) { for (int i = 0; i < n; i++) w1[i] = (int)d0[i], f1[i] = (float)d1[i]; }
N static void cvt_u(int n) { for (int i = 0; i < n; i++) b2[i] = b1[i] + 3, d1[i] = v0[i], f1[i] = v1[i], q1[i] = (i64)f0[i]; }
N static void ext_all(int n) { for (int i = 0; i < n; i++) b0[i] ^= 5, h0[i] = b1[i], w0[i] = (i8)b1[i], q0[i] = (i16)h1[i], q1[i] += w1[i], v0[i] += h1[i]; }
N static void back(int n) { for (int i = n - 1; i >= 0; i--) w0[i] = w1[i] * 3 + i; }
N static void back64(i64 n) { for (i64 i = n - 1; i >= 0; i--) q0[i] = q1[i] + i, d0[i] = d1[i] * 2; }
N static void back8(i64 n) { for (i64 i = n - 1; i >= 0; i--) b0[i] = b1[i] + (u8)i; }
N static void back_if(int n) { for (int i = n - 1; i >= 0; i--) if (w1[i] > 0) w0[i] = w1[i] * 3; }
N static void back_if64(i64 n) { for (i64 i = n - 1; i >= 0; i--) if (q1[i] > 0) q0[i] = q1[i] ^ i; }
N static void back_if8(i64 n) { for (i64 i = n - 1; i >= 0; i--) if (b1[i] > 7) b0[i] = b1[i] ^ 3; }
N static void back_if16(i64 n) { for (i64 i = n - 1; i >= 0; i--) if (h1[i] > 7) h0[i] = h1[i] ^ 3; }
N static void to_front(int n) { for (int i = 0; i < n; i++) if (w1[i] > 5) w0[n - 1 - i] = w1[i]; }
N static float ordered(int n) { float s = 1; for (int i = 0; i < n; i++) if (w0[i] > 0) s += f0[i]; return s; }
N static double ordered2(int n) { double s = 1; for (int i = 0; i < n; i++) if (w0[i] > 0) s = d0[i] + s; return s; }
N static double ordered3(int n, double p) { double s = 1; for (int i = 0; i < n; i++) s += d0[i] > p ? d0[i] : 0; return s; }
N static u32 wraps(u32 i, u32 m) { u32 s = 0; for (; i > m; i++) s += i * 3; return s; }
N static u32 until(u32 i, u32 m) { u32 s = 0; for (; i != m; i++) s += v0[i & 255] * 3; return s; }
N static i32 checked(int n) { u32 s = 0; for (int i = 0; i < n; i++) { if ((unsigned)i >= 280) stop(); s += w0[i]; } return s; }
N static i32 checked2(u32 n, u32 m) { u32 s = 0; for (u32 i = 0; i < n; i++) { if (i >= 280 || i + 2 >= m) stop(); s += w0[i] ^ w1[i + 2]; } return s; }
N static void narrow(int n) { for (int i = 0; i < n; i++) h0[i] = (u8)(h1[i] + 3); }
N static void narrow2(int n) { for (int i = 0; i < n; i++) h0[i] = (u16)((u8)(h1[i] * 3) + (i8)(h0[i] ^ 7)); }
N static void iv64(int n) { for (int i = 0; i < n; i++) q0[i] = (i64)i * 3 + q1[i], w0[i] = i + w1[i]; }
N static void iv64b(i64 n) { for (i64 i = 0; i < n; i++) q0[i] = i + q1[i], w0[i] = w1[i] + 1; }
N static u64 iv64c(i64 n) { u64 s = 0; for (i64 i = 0; i < n; i++) s ^= i, w0[i] = w1[i] ^ 1; return s; }
N static void downn(int n, int m) { for (int i = n; i >= m; i--) w0[i] = w1[i] + 2; }
N static void downg(int n, int m) { for (int i = n; i > m; i--) w0[i] = w1[i] ^ 2; }
N static void le(int m, int n) { for (int i = m; i <= n; i++) w0[i] = w1[i] ^ 12; }

static u64 hash(void)
{
    u64 h = 1;
#define H(a) for (size_t i = 0; i < sizeof a; i++) h = h * 0x100000001b3ull ^ ((u8 *)a)[i]
    H(b0); H(b1); H(b2); H(h0); H(h1); H(w0); H(w1); H(w2); H(v0); H(v1); H(v2); H(v3); H(q0); H(q1); H(f0); H(f1); H(d0); H(d1);
    return h;
}
static u32 seed;
static u32 rnd(void) { seed = seed * 1103515245 + 12345; return seed >> 12; }
static void fill(void)
{
    seed = 12345;
    for (int i = 0; i < M; i++) {
#define R rnd()
        b0[i] = R, b1[i] = R, b2[i] = R, h0[i] = R, h1[i] = R, w0[i] = (i32)R - 500000, w1[i] = (i32)R - 500000, w2[i] = R;
        v0[i] = R & R, v1[i] = R & R, v2[i] = R, v3[i] = R * 4099, q0[i] = (i64)R * 77777 - 9999999999, q1[i] = (i64)R * 7777 - 999999999;
        f0[i] = (i32)R - 500000, f1[i] = R / 8.0f, d0[i] = (i32)R / 4.0 - 100000, d1[i] = (i32)R / 16.0 - 30000;
    }
}
#define DO(x) fill(), x, printf("%s %d %016llx\n", #x, n, (unsigned long long)hash())
#define VAL(x) fill(), printf("%s %d %lld\n", #x, n, (long long)(x))
int main(void)
{
    static const int counts[] = { 0, 1, 3, 7, 16, 31, 64 - 2, 150, 270 };
    for (int k = 0; k < 9; k++) {
        int n = counts[k];
        DO(index_u(n)); if (n <= 64) { DO(frame2(n, 1, 3)); DO(frame1(n, 2)); }
        DO(rot16(n)); DO(rot32(n)); DO(neg(n)); VAL(pick(n)); VAL(picku(n)); DO(picku2(n)); VAL(test(n)); DO(test2(n)); DO(logic(n)); DO(logic2(n));
        DO(wide_mask(n)); DO(wide_mask2(n)); DO(cvt_up(n)); DO(cvt_up2(n)); DO(cvt_down(n)); DO(cvt_down2(n)); DO(cvt_u(n)); DO(ext_all(n));
        DO(back(n)); DO(back64(n)); DO(back8(n)); DO(back_if(n)); DO(back_if64(n)); DO(back_if8(n)); DO(back_if16(n)); DO(to_front(n));
        VAL(ordered(n)); VAL(ordered2(n)); VAL(ordered3(n, 5)); VAL(wraps((u32)-n, 5)); VAL(until(5, 5 + n)); VAL(checked(n)); VAL(checked2(n, 298));
        DO(narrow(n)); DO(narrow2(n)); DO(iv64(n)); DO(iv64b(n)); VAL(iv64c(n)); DO(downn(n, 2)); DO(downg(n, 1)); DO(le(2, n));
    }
    return 0;
}
