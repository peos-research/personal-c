/* The IR's vector loops of minimum and maximum reductions (IR.7,
   xv_minmax): if (x > m) m = x and the ternaries in every order, > and >=
   (ties: the scalar loop's choice), min and max, signed and unsigned, of
   ints, longs (signed: vpcmpgtq; unsigned: scalar), bytes and shorts
   (compared as ints, through their extensions: a start of another sign
   or upper bits than the values, the type's extremes as starts and
   values), of values computed, counting down, two reductions in one loop
   and one beside a sum; a start from a parameter equal to elements (>=
   takes the element, > keeps the start); an index of the maximum (the
   comparison read twice: scalar); every count around the lanes. The
   expected output is gcc's. */
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

#define NI __attribute__((noinline)) static
NI int imax(const int *a, int n) { int m = a[0]; for (int i = 1; i < n; i++) if (a[i] > m) m = a[i]; return m; }
NI int imaxe(const int *a, int n, int m) { for (int i = 0; i < n; i++) if (a[i] >= m) m = a[i]; return m; }
NI int imin(const int *a, int n) { int m = INT_MAX; for (int i = 0; i < n; i++) m = a[i] < m ? a[i] : m; return m; }
NI int imin2(const int *a, int n, int m) { for (int i = 0; i < n; i++) m = m > a[i] ? a[i] : m; return m; }
NI int imax3(const int *a, int n, int m) { for (int i = 0; i < n; i++) m = m >= a[i] ? m : a[i]; return m; }
NI unsigned umax(const unsigned *a, int n) { unsigned m = 0; for (int i = 0; i < n; i++) if (a[i] > m) m = a[i]; return m; }
NI unsigned umin(const unsigned *a, int n, unsigned m) { for (int i = 0; i < n; i++) if (a[i] <= m) m = a[i]; return m; }
NI long lmax(const long *a, int n) { long m = LONG_MIN; for (int i = 0; i < n; i++) if (a[i] > m) m = a[i]; return m; }
NI long lmin(const long *a, int n, long m) { for (int i = 0; i < n; i++) m = a[i] <= m ? a[i] : m; return m; }
NI unsigned long ulmax(const unsigned long *a, int n) { unsigned long m = 0; for (int i = 0; i < n; i++) if (a[i] > m) m = a[i]; return m; }
NI uint8_t bmax(const uint8_t *a, int n) { uint8_t m = 0; for (int i = 0; i < n; i++) if (a[i] > m) m = a[i]; return m; }
NI uint8_t bmin(const uint8_t *a, int n, uint8_t m) { for (int i = 0; i < n; i++) if (a[i] <= m) m = a[i]; return m; }
NI int8_t cmin(const int8_t *a, int n) { int8_t m = 127; for (int i = 0; i < n; i++) if (a[i] < m) m = a[i]; return m; }
NI int8_t cmax(const int8_t *a, int n, int8_t m) { for (int i = 0; i < n; i++) if (a[i] >= m) m = a[i]; return m; }
NI short smin(const short *a, int n) { short m = SHRT_MAX; for (int i = 0; i < n; i++) if (a[i] < m) m = a[i]; return m; }
NI short smaxe(const short *a, int n) { short m = SHRT_MIN; for (int i = 0; i < n; i++) if (a[i] >= m) m = a[i]; return m; }
NI unsigned short usmax(const unsigned short *a, int n, unsigned short m) { for (int i = 0; i < n; i++) m = a[i] > m ? a[i] : m; return m; }
NI int summax(const int *a, const int *b, int n) { int m = INT_MIN; for (int i = 0; i < n; i++) { int x = a[i] + b[i]; if (x > m) m = x; } return m; }
NI int revmax(const int *a, int n) { int m = INT_MIN; for (int i = n - 1; i >= 0; i--) if (a[i] > m) m = a[i]; return m; }
NI int minmax(const int *a, int n, int *mx)
{
    int lo = INT_MAX, hi = INT_MIN;
    for (int i = 0; i < n; i++) {
        lo = a[i] < lo ? a[i] : lo;
        hi = a[i] > hi ? a[i] : hi;
    }
    *mx = hi;
    return lo;
}
NI int maxsum(const int *a, int n, long *s)
{
    int m = INT_MIN;
    long t = 0;
    for (int i = 0; i < n; i++) {
        t += a[i];
        if (a[i] > m) m = a[i];
    }
    *s = t;
    return m;
}
NI int argmax(const int *a, int n)
{
    int m = INT_MIN, k = -1;
    for (int i = 0; i < n; i++)
        if (a[i] > m) m = a[i], k = i;
    return k;
}

#define N 300
static int A[N], B[N];
static unsigned U[N];
static long LA[N];
static unsigned long UL[N];
static uint8_t B8[N];
static int8_t C8[N];
static short S16[N];
static unsigned short US[N];
static uint64_t h;
static void mix(uint64_t x) { h = (h ^ x) * 0x100000001b3ULL; }

int main(void)
{
    static const int ns[] = { 0, 1, 2, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100, 299 };
    for (int seed = 0; seed < 4; seed++)
        for (unsigned t = 0; t < sizeof ns / sizeof ns[0]; t++) {
            int n = ns[t];
            h = 0;
            for (int i = 0; i < N; i++) {
                int v = (int)((unsigned)(i * 2654435761u + seed * 977u) >> 7) % 2001 - 1000;
                if (seed == 1)
                    v = 5;   /* (all equal: ties everywhere) */
                A[i] = v, B[i] = (i * 13) % 7 - 3;
                U[i] = (unsigned)v * 3u;
                LA[i] = (long)v * 4000000001L;
                UL[i] = (unsigned long)LA[i];
                B8[i] = (uint8_t)v, C8[i] = (int8_t)v, S16[i] = (short)(v * 31), US[i] = (unsigned short)(v * 31);
            }
            if (seed == 2 && n > 3) {
                /* (the extremes among the values) */
                A[n / 2] = INT_MIN, A[n / 3] = INT_MAX, U[n - 1] = UINT_MAX, U[n / 2] = 0;
                LA[n / 3] = LONG_MIN, LA[n - 2] = LONG_MAX, B8[n / 2] = 255, B8[1] = 0;
                C8[n / 2] = -128, C8[2] = 127, S16[n - 1] = SHRT_MIN, S16[n / 3] = SHRT_MAX, US[n / 2] = 65535;
            }
            if (n)
                mix((uint64_t)imax(A, n));
            mix((uint64_t)imaxe(A, n, 5)), mix((uint64_t)imaxe(A, n, INT_MIN));
            mix((uint64_t)imin(A, n));
            mix((uint64_t)imin2(A, n, 5)), mix((uint64_t)imin2(A, n, -1000));
            mix((uint64_t)imax3(A, n, 5)), mix((uint64_t)imax3(A, n, INT_MIN));
            mix(umax(U, n)), mix(umin(U, n, 15)), mix(umin(U, n, UINT_MAX));
            mix((uint64_t)lmax(LA, n)), mix((uint64_t)lmin(LA, n, 20000000005L)), mix((uint64_t)lmin(LA, n, LONG_MAX));
            mix(ulmax(UL, n));
            mix(bmax(B8, n)), mix(bmin(B8, n, 5)), mix(bmin(B8, n, 255));
            mix((uint64_t)cmin(C8, n)), mix((uint64_t)cmax(C8, n, 5)), mix((uint64_t)cmax(C8, n, -128));
            mix((uint64_t)smin(S16, n)), mix((uint64_t)smaxe(S16, n));
            mix(usmax(US, n, 155)), mix(usmax(US, n, 0));
            mix((uint64_t)summax(A, B, n));
            mix((uint64_t)revmax(A, n));
            {
                int hi, lo = minmax(A, n, &hi);
                long s;
                mix((uint64_t)lo), mix((uint64_t)hi);
                mix((uint64_t)maxsum(A, n, &s)), mix((uint64_t)s);
            }
            mix((uint64_t)argmax(A, n));
            printf("%d %d %016llx\n", seed, n, (unsigned long long)h);
        }
    return 0;
}
