/* The IR's vector loops of floating minimum and maximum reductions (IR.7,
   xv_fminmax): if (x > m) m = x and the ternaries in every order, > >= <
   <=, float and double, starts from a parameter, a constant and a[0];
   a double of floats beside an int minimum and a float sum; fmaxf and the
   like (scalar). The scalar loop's result is exact to the
   bit: which of -0.0 and +0.0 it keeps (the first or the last of equal
   values), NaNs passed over or taken (an unordered comparison: the
   arms the other way round), a NaN start kept or replaced, NaNs of
   other payloads and signs, infinities, denormals; every count from 0 to
   70, the values from pools that make each of those likely. The bits of
   each result go into a hash; the expected output is gcc's. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NI __attribute__((noinline)) static

/* take x where x > m (ordered: NaN x never, a NaN start kept) */
#define A_GT(m, x) if ((x) > (m)) (m) = (x)
#define A_GE(m, x) (m) = (x) >= (m) ? (x) : (m)
#define A_LT(m, x) (m) = (x) < (m) ? (x) : (m)
#define A_LE(m, x) if ((x) <= (m)) (m) = (x)
#define A_MLT(m, x) (m) = (m) < (x) ? (x) : (m)
#define A_MGE(m, x) (m) = (m) >= (x) ? (x) : (m)
/* the arms the other way round: x taken where the comparison is false
   (unordered: NaN x taken, a NaN start replaced) */
#define B_GT(m, x) (m) = (m) > (x) ? (m) : (x)
#define B_GE(m, x) (m) = (m) >= (x) ? (m) : (x)
#define B_LT(m, x) (m) = (m) < (x) ? (m) : (x)
#define B_LE(m, x) (m) = (m) <= (x) ? (m) : (x)
#define B_XGT(m, x) (m) = (x) > (m) ? (m) : (x)
#define B_XLE(m, x) (m) = (x) <= (m) ? (m) : (x)
/* the builtins */
#define C_MAXF(m, x) (m) = fmaxf((m), (x))
#define C_MAXF2(m, x) (m) = fmaxf((x), (m))
#define C_MINF(m, x) (m) = fminf((m), (x))
#define C_MAX(m, x) (m) = fmax((m), (x))
#define C_MIN2(m, x) (m) = fmin((x), (m))

#define FP(name, T, OP) \
    NI T name(const T *a, int n, T m) { for (int i = 0; i < n; i++) OP(m, a[i]); return m; }
#define FK(name, T, K, OP) \
    NI T name(const T *a, int n) { T m = K; for (int i = 0; i < n; i++) OP(m, a[i]); return m; }
#define F0(name, T, OP) \
    NI T name(const T *a, int n) { T m = a[0]; for (int i = 1; i < n; i++) OP(m, a[i]); return m; }

FP(fa_gt, float, A_GT) FP(fa_ge, float, A_GE) FP(fa_lt, float, A_LT) FP(fa_le, float, A_LE)
FP(fa_mlt, float, A_MLT) FP(fa_mge, float, A_MGE)
FP(fb_gt, float, B_GT) FP(fb_ge, float, B_GE) FP(fb_lt, float, B_LT) FP(fb_le, float, B_LE)
FP(fb_xgt, float, B_XGT) FP(fb_xle, float, B_XLE)
FP(da_gt, double, A_GT) FP(da_ge, double, A_GE) FP(da_lt, double, A_LT) FP(da_le, double, A_LE)
FP(db_gt, double, B_GT) FP(db_ge, double, B_GE) FP(db_lt, double, B_LT) FP(db_le, double, B_LE)
FK(fk_gt, float, -INFINITY, A_GT) FK(fk_ge0, float, 0.0f, A_GE) FK(fk_bgt0, float, -0.0f, B_GT)
FK(fk_lt, float, INFINITY, A_LT) FK(fk_ble, float, 1.0f, B_LE)
FK(dk_gt0, double, 0.0, A_GT) FK(dk_ble, double, -INFINITY, B_LE)
F0(f0_gt, float, A_GT) F0(f0_le, float, A_LE) F0(f0_bge, float, B_GE) F0(f0_blt, float, B_LT)
F0(d0_ge, double, A_GE) F0(d0_bgt, double, B_GT)
FP(fc_max, float, C_MAXF) FP(fc_max2, float, C_MAXF2) FP(fc_min, float, C_MINF)
FP(dc_max, double, C_MAX) FP(dc_min2, double, C_MIN2)

/* a minimum and a maximum in one loop, beside a sum */
NI float fminmax(const float *a, int n, float *hi, int *s)
{
    float lo = INFINITY, h = -INFINITY;
    int t = 0;
    for (int i = 0; i < n; i++) {
        lo = a[i] < lo ? a[i] : lo;
        h = h > a[i] ? h : a[i];
        t += i;
    }
    *hi = h, *s = t;
    return lo;
}

/* a double from floats (pairs of 4 lanes in 8), beside an int minimum and a
   float sum in the source's order (given back with the rest where the
   scalar loop runs again) */
NI double dfmax(const float *a, const int *b, int n, double m, int *lo, float *s)
{
    int l = 1000;
    float t = 0.5f;
    for (int i = 0; i < n; i++) {
        double x = a[i];
        m = x > m ? x : m;
        l = b[i] < l ? b[i] : l;
        t += a[i];
    }
    *lo = l, *s = t;
    return m;
}

static uint32_t rs = 12345;
static uint32_t rnd(void) { rs = rs * 1103515245u + 12345u; return rs >> 8; }
static uint64_t h = 1469598103934665603ull;
static void mix(uint64_t v) { for (int k = 0; k < 8; k++) h = (h ^ (v >> 8 * k & 255)) * 1099511628211ull; }
static float fb(uint32_t u) { float x; memcpy(&x, &u, 4); return x; }
static double db(uint64_t u) { double x; memcpy(&x, &u, 8); return x; }
static void mf(float x) { uint32_t u; memcpy(&u, &x, 4); mix(u); }
static void md(double x) { uint64_t u; memcpy(&u, &x, 8); mix(u); }

/* the pools: zeros of both signs, NaNs (quiet, payloads, signs, a
   signaling one), infinities, the extremes, a denormal, small values with
   many equal */
static const uint32_t fpool[] = { 0x00000000, 0x80000000, 0x7fc00000, 0xffc00000, 0x7fc12345, 0xffd00001, 0x7f800001,
    0x7f800000, 0xff800000, 0x7f7fffff, 0xff7fffff, 0x00000001, 0x80000001, 0x3f800000, 0xbf800000 };
static const uint64_t dpool[] = { 0, 0x8000000000000000ull, 0x7ff8000000000000ull, 0xfff8000000000000ull,
    0x7ff8000000012345ull, 0xfff8000000000001ull, 0x7ff0000000000001ull, 0x7ff0000000000000ull, 0xfff0000000000000ull,
    0x7fefffffffffffffull, 0xffefffffffffffffull, 1, 0x8000000000000001ull, 0x3ff0000000000000ull, 0xbff0000000000000ull };
#define NP 15

/* element k of a profile: 0 any of the pool, 1 zeros and negatives
   (a maximum of 0), 2 zeros and positives, 3 small values (ties) and one
   NaN or none, 4 NaNs only, 5 small values with zeros, 6 infinities and
   zeros, 7 the pool's first nine (zeros, NaNs, infinities) */
static int pick(int prof)
{
    switch (prof) {
    case 1: return (int[]){ 0, 1, 8, 10, 12, 14, 0, 1 }[rnd() % 8];
    case 2: return (int[]){ 0, 1, 7, 9, 11, 13, 0, 1 }[rnd() % 8];
    case 4: return 2 + rnd() % 5;
    case 6: return (int[]){ 0, 1, 7, 8 }[rnd() % 4];
    case 7: return rnd() % 9;
    default: return rnd() % NP;
    }
}

int main(void)
{
    static float A[80];
    static double D[80];
    static float AQ[80];    /* (for fmaxf and the like: one NaN and no -0.0: libm's and pecc's of two NaNs, of -0.0 and +0.0 differ) */
    static double DQ[80];
    for (int n = 0; n <= 70; n++) {
        for (int tr = 0; tr < 16; tr++) {
            int prof = tr % 8;
            for (int k = 0; k < 80; k++) {
                if (prof == 3 || prof == 5) {
                    int v = (int)(rnd() % 9) - 4;
                    A[k] = (float)v / 2, D[k] = (double)v / 4;
                    if (prof == 5 && v == 0 && rnd() % 2)
                        A[k] = -0.0f, D[k] = -0.0;
                } else {
                    int p = pick(prof);
                    A[k] = fb(fpool[p]), D[k] = db(dpool[p]);
                }
            }
            if (prof == 3 && n && tr & 8) {
                int at = (int)(rnd() % (unsigned)n);
                A[at] = fb(fpool[2 + rnd() % 5]), D[at] = db(dpool[2 + rnd() % 5]);
            }
            for (int k = 0; k < 80; k++)
                AQ[k] = A[k] != A[k] ? fb(0x7fc00000) : A[k] + 0.0f, DQ[k] = D[k] != D[k] ? db(0x7ff8000000000000ull) : D[k] + 0.0;
            for (int s = 0; s < NP + 2; s++) {
                float fs = s < NP ? fb(fpool[s]) : s == NP ? 0.5f : -2.0f;
                double ds = s < NP ? db(dpool[s]) : s == NP ? 0.25 : -2.0;
                mf(fa_gt(A, n, fs)), mf(fa_ge(A, n, fs)), mf(fa_lt(A, n, fs)), mf(fa_le(A, n, fs));
                mf(fa_mlt(A, n, fs)), mf(fa_mge(A, n, fs));
                mf(fb_gt(A, n, fs)), mf(fb_ge(A, n, fs)), mf(fb_lt(A, n, fs)), mf(fb_le(A, n, fs));
                mf(fb_xgt(A, n, fs)), mf(fb_xle(A, n, fs));
                md(da_gt(D, n, ds)), md(da_ge(D, n, ds)), md(da_lt(D, n, ds)), md(da_le(D, n, ds));
                md(db_gt(D, n, ds)), md(db_ge(D, n, ds)), md(db_lt(D, n, ds)), md(db_le(D, n, ds));
                if (fs != fs)
                    fs = fb(0x7fc00000), ds = db(0x7ff8000000000000ull);
                fs += 0.0f, ds += 0.0;
                mf(fc_max(AQ, n, fs)), mf(fc_max2(AQ, n, fs)), mf(fc_min(AQ, n, fs));
                md(dc_max(DQ, n, ds)), md(dc_min2(DQ, n, ds));
            }
            mf(fk_gt(A, n)), mf(fk_ge0(A, n)), mf(fk_bgt0(A, n)), mf(fk_lt(A, n)), mf(fk_ble(A, n));
            md(dk_gt0(D, n)), md(dk_ble(D, n));
            if (n) {
                mf(f0_gt(A, n)), mf(f0_le(A, n)), mf(f0_bge(A, n)), mf(f0_blt(A, n));
                md(d0_ge(D, n)), md(d0_bgt(D, n));
            }
            {
                static int B[80];
                int lo;
                float t;
                for (int k = 0; k < 80; k++)
                    B[k] = (int)(rnd() % 2001) - 1000;
                md(dfmax(A, B, n, n % 3 ? -1.0 : db(dpool[2]), &lo, &t)), mix((uint64_t)lo), mf(t);
            }
            {
                float hi;
                int t;
                mf(fminmax(A, n, &hi, &t)), mf(hi), mix((uint64_t)t);
            }
        }
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    /* a few results as they are */
    {
        float z[8] = { -0.0f, 0.0f, -0.0f, 0.0f, -0.0f, 0.0f, -0.0f, 0.0f };
        float q[9] = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
        uint32_t u;
        float r[6];
        q[4] = fb(0x7fc12345);
        r[0] = fa_gt(z, 8, -1), r[1] = fa_ge(z, 8, -1), r[2] = fb_gt(z, 8, -1);
        r[3] = fb_gt(q, 9, 0), r[4] = fb_gt(q, 5, 0), r[5] = fa_gt(q, 9, fb(0xffc00001));
        for (int k = 0; k < 6; k++) {
            memcpy(&u, &r[k], 4);
            printf("%08x%c", u, k == 5 ? '\n' : ' ');
        }
    }
    return 0;
}
