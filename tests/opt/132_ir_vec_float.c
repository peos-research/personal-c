/* The IR's vector loops of floats (IR.7): int32 to float and double and
   back (truncated; NaN, infinities and values out of range give
   0x80000000 as cvttss2si does; ints past 2^24 rounded), bytes and
   shorts to float through their extensions, float to double and back
   (rounded, NaN kept, overflow to infinity), comparisons of every
   predicate as masks to ints and blends (NaN on either side, -0.0 against
   +0.0), a < b ? a : b and the other forms of minss and maxss and those
   that are not (their equal and unordered cases go the other way), fabs
   and negation as bit operations, sqrt (of negatives, -0.0, infinity), a
   merge register carried from round to round; every count around the
   lanes. The expected output is gcc's. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NI __attribute__((noinline)) static
#define N 67

NI void itof(float *d, const int *a, int n) { for (int i = 0; i < n; i++) d[i] = (float)a[i]; }
NI void itod(double *d, const int *a, int n) { for (int i = 0; i < n; i++) d[i] = (double)a[i]; }
NI void ftoi(int *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = (int)a[i]; }
NI void dtoi(int *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = (int)a[i]; }
NI void u8tof(float *d, const uint8_t *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] * (1.0f / 255); }
NI void s16tof(float *d, const short *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i]; }
NI void ftod(double *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i]; }
NI void dtof(float *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = (float)a[i]; }
NI void flt(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i]; }
NI void fle(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] <= b[i]; }
NI void fgt(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] > b[i]; }
NI void fge(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] >= b[i]; }
NI void feq(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] == b[i]; }
NI void fne(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] != b[i]; }
NI void fun(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = isunordered(a[i], b[i]); }
NI void fnlt(int *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = !(a[i] < b[i]); }
NI void dlt(long *d, const double *a, const double *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? -1 : 7; }
NI int fcnt(const float *a, float t, int n) { int c = 0; for (int i = 0; i < n; i++) c += a[i] > t; return c; }
NI void fmin1(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? a[i] : b[i]; }
NI void fmax1(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] > b[i] ? a[i] : b[i]; }
NI void fmin2(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = b[i] > a[i] ? a[i] : b[i]; }
NI void fmin3(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] <= b[i] ? a[i] : b[i]; }
NI void fmax3(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] >= b[i] ? a[i] : b[i]; }
NI void dmin1(double *d, const double *a, const double *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] < b[i] ? a[i] : b[i]; }
NI void dmax3(double *d, const double *a, const double *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] >= b[i] ? a[i] : b[i]; }
NI void fclamp(float *d, const float *a, int n) { for (int i = 0; i < n; i++) { float x = a[i] < 0.0f ? 0.0f : a[i]; d[i] = x > 1.0f ? 1.0f : x; } }
NI void fsel(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = a[i] != b[i] ? a[i] * 2.0f : b[i] - 1.0f; }
NI void ffabs(float *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_fabsf(a[i]); }
NI void fneg(float *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = -a[i]; }
NI void dfabs(double *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_fabs(a[i]); }
NI void dneg(double *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = -a[i]; }
NI void fsq(float *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_sqrtf(a[i]); }
NI void dsq(double *d, const double *a, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_sqrt(a[i]); }
NI void fhyp(float *d, const float *a, const float *b, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_sqrtf(a[i] * a[i] + b[i] * b[i]); }
NI void itofs(float *d, const int *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = (float)a[i] * 0.5f; }
NI void ftoiadd(int *d, const float *a, const int *b, int n) { for (int i = 0; i < n; i++) d[i] = (int)(a[i] * 3.0f) + b[i]; }
NI float itof_last(const int *a, int n) { float x = 0; for (int i = 0; i < n; i++) x = (float)a[i]; return x; }

static unsigned fb(float x) { unsigned u; memcpy(&u, &x, 4); return u; }
static unsigned long db(double x) { unsigned long u; memcpy(&u, &x, 8); return u; }
static unsigned long h;
static void mix(unsigned long v) { h = (h ^ v) * 0x100000001b3UL; }

static const float fs[] = { 0.0f, -0.0f, 1.0f, -1.0f, 0.5f, -0.5f, 1.5f, 2.5f, -2.5f, 1e-40f, -1e-40f,
                            3.4e38f, -3.4e38f, 2147483520.0f, 2147483648.0f, -2147483648.0f, -2147483904.0f,
                            16777217.0f, 1e10f, -1e10f, 0.99999994f };
static const int is[] = { 0, 1, -1, 16777217, -16777217, 2147483647, -2147483647 - 1, 123456789, -33554435, 7 };

int main(void)
{
    static float a[N], b[N], fd[N];
    static double da[N], dbb[N], dd[N];
    static int ia[N], id[N];
    static long ld[N];
    static uint8_t ua[N];
    static short sa[N];
    float nan, inf = INFINITY;
    unsigned qn = 0x7fc00123u;
    memcpy(&nan, &qn, 4);
    int n, i, r;
    for (r = 0; r < 3; r++) {
        for (i = 0; i < N; i++) {
            int k = i * 7 + r * 3;
            a[i] = fs[k % (int)(sizeof fs / sizeof *fs)];
            b[i] = fs[(k / 3 + r) % (int)(sizeof fs / sizeof *fs)];
            if (k % 11 == 5)
                a[i] = nan;
            if (k % 13 == 4)
                b[i] = -nan;
            if (k % 17 == 3)
                a[i] = r & 1 ? inf : -inf;
            if (k % 19 == 2)
                b[i] = a[i];
            da[i] = (double)a[i] * (r == 2 ? 1e30 : 1.0) + (k % 5 == 1 ? 0.25 : 0.0);
            dbb[i] = (double)b[i];
            if (k % 23 == 6)
                da[i] = 1e300 * (k & 1 ? 1 : -1);
            ia[i] = is[k % (int)(sizeof is / sizeof *is)] + (k % 3 == 2 ? k : 0);
            ua[i] = (uint8_t)(k * 37);
            sa[i] = (short)(k * 1237);
        }
        for (n = 0; n <= N; n++) {
            int c = n;
#define F(call, arr, sz, conv) memset(arr, 0x5a, sizeof arr); call; for (i = 0; i < N; i++) mix(conv(arr[i]));
            F(itof(fd, ia, n), fd, 4, fb);
            F(itod(dd, ia, n), dd, 8, db);
            F(ftoi(id, a, n), id, 4, (unsigned));
            F(dtoi(id, da, n), id, 4, (unsigned));
            F(u8tof(fd, ua, n), fd, 4, fb);
            F(s16tof(fd, sa, n), fd, 4, fb);
            F(ftod(dd, a, n), dd, 8, db);
            F(dtof(fd, da, n), fd, 4, fb);
            F(flt(id, a, b, n), id, 4, (unsigned));
            F(fle(id, a, b, n), id, 4, (unsigned));
            F(fgt(id, a, b, n), id, 4, (unsigned));
            F(fge(id, a, b, n), id, 4, (unsigned));
            F(feq(id, a, b, n), id, 4, (unsigned));
            F(fne(id, a, b, n), id, 4, (unsigned));
            F(fun(id, a, b, n), id, 4, (unsigned));
            F(fnlt(id, a, b, n), id, 4, (unsigned));
            F(dlt(ld, da, dbb, n), ld, 8, (unsigned long));
            mix((unsigned)fcnt(a, 0.5f, n));
            F(fmin1(fd, a, b, n), fd, 4, fb);
            F(fmax1(fd, a, b, n), fd, 4, fb);
            F(fmin2(fd, a, b, n), fd, 4, fb);
            F(fmin3(fd, a, b, n), fd, 4, fb);
            F(fmax3(fd, a, b, n), fd, 4, fb);
            F(dmin1(dd, da, dbb, n), dd, 8, db);
            F(dmax3(dd, da, dbb, n), dd, 8, db);
            F(fclamp(fd, a, n), fd, 4, fb);
            F(fsel(fd, a, b, n), fd, 4, fb);
            F(ffabs(fd, a, n), fd, 4, fb);
            F(fneg(fd, a, n), fd, 4, fb);
            F(dfabs(dd, da, n), dd, 8, db);
            F(dneg(dd, da, n), dd, 8, db);
            F(fsq(fd, a, n), fd, 4, fb);
            F(dsq(dd, da, n), dd, 8, db);
            F(fhyp(fd, a, b, n), fd, 4, fb);
            F(itofs(fd, ia, n), fd, 4, fb);
            F(ftoiadd(id, b, ia, n), id, 4, (unsigned));
            mix(fb(itof_last(ia, n)));
            if (c == 0 || c == 1 || c == 7 || c == 8 || c == 9 || c == 31 || c == 33 || c == N)
                printf("r%d n%d %016lx\n", r, n, h);
        }
    }
    return 0;
}
