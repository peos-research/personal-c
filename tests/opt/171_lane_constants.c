/* Values the loop does not change, in lanes: converted to another width (the
   high half of the vector was left 0: vgen 34756491), and stored where the
   loop has made the same constant for itself already. And bytes and shorts
   copied beside a count, which has wider lanes: whole vectors went past the
   array's end (vgen 1781775). Each loop is compared with itself over a
   volatile counter, what lies after the array too. */
#include <stdio.h>
#include <string.h>

enum { MAX = 80 };
static int ia[MAX], ib[MAX], bad;
static unsigned ua[MAX], ub[MAX];
static float fa[MAX];
static double da[MAX];
static long long la[MAX];
static unsigned char ba[MAX], bb[MAX];
static unsigned short ha[MAX], hb[MAX];
static union { int i[MAX]; unsigned u[MAX]; float f[MAX]; double d[MAX]; long long l[MAX];
               unsigned char b[MAX]; unsigned short h[MAX]; } x, y;

#define LOOP(name, R, m, args, call, X) \
static __attribute__((noinline)) unsigned long long name##_v(R *restrict d, int n, args) \
{ unsigned long long s = 0; unsigned r = 0; int i; for (i = 0; i < n; i++) { X; } return s + r; } \
static __attribute__((noinline)) unsigned long long name##_s(R *restrict d, int n, args) \
{ unsigned long long s = 0; unsigned r = 0; volatile int i; for (i = 0; i < n; i++) { X; } return s + r; } \
static void name(void) \
{ \
    int n; \
    for (n = 0; n <= 70; n++) { \
        unsigned long long p, q; \
        memset(&x, 0x55, sizeof x), memset(&y, 0x55, sizeof y); \
        p = name##_v(x.m, n, call), q = name##_s(y.m, n, call); \
        if (p != q || memcmp(&x, &y, sizeof x)) \
            bad++, printf("%s: wrong at length %d\n", #name, n); \
    } \
}

/* conversions of a value from outside */
LOOP(d_to_f, float, f, double k, 1.25, d[i] = (float)k)
LOOP(d_to_i, int, i, double k, -7.75, d[i] = (int)k)
LOOP(f_to_d, double, d, float k, 1.25f, d[i] = k)
LOOP(i_to_d, double, d, int k, -3, d[i] = k)
LOOP(i_to_f, float, f, int k, -3, d[i] = k)
LOOP(f_to_i, int, i, float k, 9.5f, d[i] = (int)k)
LOOP(i_to_l, long long, l, int k, -3, d[i] = k)
LOOP(u_to_l, long long, l, unsigned k, 0xfffffff0u, d[i] = k)
LOOP(l_to_i, int, i, long long k, 0x123456789ll, d[i] = (int)k)
LOOP(d_to_f_add, float, f, double k, 1.25, d[i] = (float)k + fa[i])
LOOP(d_to_f_mix, float, f, double k, 1.25, d[i] = (float)(da[i] * k))
LOOP(d_to_f_if, float, f, double k, 1.25, if (fa[i] > 0) d[i] = (float)k)
LOOP(d_to_f_sel, float, f, double k, 1.25, d[i] = fa[i] > 1 ? (float)k : fa[i])
LOOP(d_to_i_add, int, i, double k, 77.5, d[i] = ia[i] + (int)k)
LOOP(both, double, d, float k, 1.25f, d[i] = da[i] + k)
LOOP(wide, long long, l, int k, -3, d[i] = la[i] + k)
LOOP(wide_sum, int, i, int k, -3, d[i] = k; s += (long long)ia[i] * 3 + k)

/* a constant stored that the loop made too */
LOOP(top_bit, unsigned, u, unsigned k, 9, r += ua[i] > ub[i]; d[i] = 0x80000000u)
LOOP(top_bit_if, unsigned, u, unsigned k, 9, if (ua[i] > k) d[i] = 0x80000000u)
LOOP(ones, int, i, int k, 9, r += !(ia[i] > ib[i]); d[i] = -1)
LOOP(ones_if, int, i, int k, 9, if (ia[i] <= k) d[i] = -1)
LOOP(ones_l, long long, l, long long k, 9, s += !(la[i] > k); d[i] = -1)
LOOP(zero, int, i, int k, 9, r += ia[i] != 0; d[i] = 0)
LOOP(zero_if, int, i, int k, 9, if (ia[i]) d[i] = 0)
LOOP(one, int, i, int k, 9, r += (ia[i] > ib[i]) ^ 1; d[i] = 1)
LOOP(five, int, i, int k, 9, r ^= ia[i] & 5; d[i] = 5)
LOOP(five_twice, int, i, int k, 9, r += (ia[i] ^ 5) + (ib[i] & 5); d[i] = 5)
LOOP(outside, int, i, int k, 9, r += ia[i] & k; d[i] = k)

/* bytes and shorts copied, and something counted */
LOOP(copy_count8, unsigned char, b, int k, 7, d[i] = ba[i]; r += ba[i] == k)
LOOP(copy_count16, unsigned short, h, int k, 7, d[i] = ha[i]; r += ha[i] == k)
LOOP(copy_less8, unsigned char, b, int k, 7, r += !(ba[i] < bb[i]); d[i] = ba[i])
LOOP(copy_other8, unsigned char, b, int k, 7, r += ia[i] > k; d[i] = bb[i])
LOOP(copy_other16, unsigned short, h, int k, 7, r += ia[i] > k; d[i] = hb[i])
LOOP(copy_sum8, unsigned char, b, int k, 7, r += ba[i]; d[i] = ba[i])
LOOP(copy_sum16, unsigned short, h, int k, 7, s += ha[i]; d[i] = ha[i])
LOOP(copy_long8, unsigned char, b, int k, 7, s += la[i]; d[i] = ba[i])
LOOP(copy_long16, unsigned short, h, int k, 7, s ^= la[i]; d[i] = ha[i])
LOOP(copy_down8, unsigned char, b, int k, 7, r += ba[n - 1 - i]; d[n - 1 - i] = ba[n - 1 - i])
LOOP(copy_cast8, unsigned char, b, int k, 7, r |= (signed char)ba[i] < k; d[i] = (signed char)ba[i] ^ 0)
LOOP(copy_alone8, unsigned char, b, int k, 7, d[i] = ba[i])
LOOP(copy_alone16, unsigned short, h, int k, 7, d[i] = ha[i])
LOOP(copy_if8, unsigned char, b, int k, 7, if (ia[i] > k) d[i] = ba[i])

int main(void)
{
    unsigned v = 12345;
    int i;
    for (i = 0; i < MAX; i++) {
        v = v * 1103515245u + 12345u, ia[i] = (int)v >> v % 31;
        v = v * 1103515245u + 12345u, ib[i] = v % 5 ? (int)v >> v % 31 : ia[i];
        if (i % 6 == 0)
            ia[i] = 0;
        ua[i] = v * 7 >> v % 32, ub[i] = v >> 16, la[i] = (long long)ia[i] * (i % 4 ? 1 : 1000003);
        ba[i] = v % 3 ? v >> 11 : 7, bb[i] = v >> 19, ha[i] = v % 3 ? v >> 9 : 7, hb[i] = v >> 13;
        fa[i] = (float)(i * 7 % 13 - 6) / 4, da[i] = (double)(i * 5 % 17 - 8) / 8;
    }
    d_to_f(), d_to_i(), f_to_d(), i_to_d(), i_to_f(), f_to_i(), i_to_l(), u_to_l(), l_to_i();
    d_to_f_add(), d_to_f_mix(), d_to_f_if(), d_to_f_sel(), d_to_i_add(), both(), wide(), wide_sum();
    top_bit(), top_bit_if(), ones(), ones_if(), ones_l(), zero(), zero_if(), one(), five(), five_twice(), outside();
    copy_count8(), copy_count16(), copy_less8(), copy_other8(), copy_other16(), copy_sum8(), copy_sum16();
    copy_long8(), copy_long16(), copy_down8(), copy_cast8(), copy_alone8(), copy_alone16(), copy_if8();
    printf("constants: %d wrong\n", bad);
    return bad != 0;
}
