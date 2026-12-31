/* Operands of floating operations that are neither a register nor a constant of their width in memory: one half of a
 * double's constant, a value with nothing in it (in code that never runs), thread-local ones; equal and not equal
 * where the equal way is a loop. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint32_t u32; typedef uint64_t u64; typedef uint8_t u8;
#define N __attribute__((noinline))

union pun { double d; float f[2]; u64 q; u32 w[2]; };
/* the low half of a constant of 64 bits */
N static float half(float x) { union pun u; u.q = 0x4010000040400000ull; return x + u.f[0]; }
N static float half2(float x) { union pun u; u.q = 0x4010000040400000ull; return x * u.f[0] - u.f[1]; }
N static float half3(float x) { union pun u; u.d = 0x1.0000040400000p2; float y = u.f[0]; return x < y ? x : y; }
N static float half4(float x) { union pun u; u.d = 0x1.0000040400000p2; float y = u.f[0]; return x < y ? y : x; }
N static float half5(float x) { union pun u; u.d = 0x1.0000040400000p2; return x / u.f[0] + u.f[1]; }
N static float words(u32 a, float x) { union { u32 w; float f; } u = { a }; return x - u.f + (x < u.f ? x : u.f); }
N static double words64(u64 a, double x) { union { u64 w; double f; } u = { a }; return x - u.f + (x < u.f ? u.f : x); }
N static float zero(float x) { float z = 0; x += z; return x < z ? x : z; }
N static double neg_zero(double x) { double z = -0.0; x -= z; return x < z ? z : x; }

/* no value at all: never run */
static volatile int never;
N static float nothing(float a) { if (never) { float u; return a < u ? a : u; } return a; }
N static double nothing2(double a) { if (never) { double u; a += u; a = u < a ? a : u; a = a * u; return a / u; } return a + 1; }
N static double nothing3(double a, int n) { double u; for (int i = 0; i < n; i++) { if (i == 0) u = a; else u = u * a; } if (n > 0) return u; return a; }

/* thread-local ones, scalars and vectors, read and written */
static _Thread_local double td = 1.5, ta[4] = { 1, 2, 3, 4 };
static _Thread_local float tf = 2.5f, tb[4] = { 1, 2, 3, 4 };
_Thread_local double tg = 9;
static _Thread_local struct { double a, b; float c; } ts = { 1, 2, 3 };
N static double tls(double x) { td += x; tf *= 2; return td + tf; }
N static double tls2(double x) { double y = td; ta[1] = x + y; ta[2] = ta[1] * ta[3]; tb[3] = tf; tg = x; return tb[3] - tb[1] + ta[2]; }
N static double tls3(int i, double x) { ta[i & 3] = x; tb[i & 3] += 1; ts.b = ta[(i + 1) & 3]; ts.c = tb[i & 3]; return ts.a + ts.b * ts.c + tg; }
N static double tls_sum(int n) { double s = 0; for (int i = 0; i < n; i++) { s += ta[i & 3] * td; td = s; tf += 1; } return s + tf; }

/* loops whose way on is the equal one */
N static int same_run(const float *p, int n) { int k = 0, e; do { k++; e = p[k] == p[k - 1]; } while (e && k < n); return k; }
N static int same(double a, double b) { int k = 0, e; do { k++; a += 1; b += k == 4 ? 2 : 1; e = a == b; } while (e); return k; }
N static int same2(double a, double b) { int k = 0; for (;;) { k++; a *= 2; b = b * 2 + (k == 5); int e = a == b; if (e) continue; return k; } }
N static int differ(float a, float b) { int k = 0; do { k++; a += 1; b += 2; } while (a != b && k < 50); return k; }
N static int differ2(double a, double b) { int k = 0, e; do { k++; a += 1; b += 2; e = a != b; } while (e); return k; }

int main(void)
{
    static float p[20] = { 1, 1, 1, 1, 1, 2, 2, 2, 3 };
    for (int i = -3; i < 7; i++) {
        float x = i * 0.75f;
        printf("%g %g %g %g %g\n", half(x), half2(x), half3(x), half4(x), half5(x));
        printf("%g %g %g %g\n", words(0x3fc00000, x), words64(0x4000000000000000ull, x), zero(x), neg_zero(x));
        printf("%g %g %g\n", nothing(x), nothing2(x), nothing3(x, i));
        printf("%g\n", tls(x)); printf("%g\n", tls2(x)); printf("%g\n", tls3(i, x)); printf("%g\n", tls_sum(3) / 1024);
        td = i;
    }
    printf("%d %d %d %d %d %d %d\n", same_run(p, 9), same_run(p + 4, 9), same_run(p + 5, 2), same(1, 1), same(1, 2), same2(3, 3), same2(3, 4));
    printf("%d %d %d\n", differ(9, 1), differ(1.5f, 1), differ2(20, 1));
    return 0;
}
