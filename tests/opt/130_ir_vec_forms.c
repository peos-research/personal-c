/* The IR's vector loops of other tests than i < n (IR.7, xv_form): i <=
   n (signed, unsigned, 64 bits; n the largest value but one, and bounds
   at the far end of the range through pointers moved there), i != n
   from 0 and from another start, and loops counting down: i >= lo, i >
   lo, i != lo, signed and unsigned, 32 and 64 bits, the lowest values
   but one; while (i-- > 0) (its header steps: scalar), pointers
   stepped while n >= c (unsigned, signed, steps of 1, 2, 4) and the counter in
   lanes (scalar down); maps of ints, bytes in their own lanes, 64-bit
   values made from ints (pairs), floats (the round of half the lanes),
   an if's store (masked), structs' members, reductions (+ ^ | &, a
   count), a copy one place up and one place down in the same array
   (down, the first is memmove's order and is vectorized, the second reads
   what the round before wrote: the run-time check leaves it to the
   scalar loop), every count around the lanes. The expected output is
   gcc's. */
#include <limits.h>
#include <stdint.h>
#include <stdio.h>

struct pt { int x, y; };

#define NI __attribute__((noinline)) static
NI void le_i(int *d, const int *a, int n) { for (int i = 0; i <= n; i++) d[i] = a[i] * 3 + 1; }
NI void le_u(int *d, const int *a, unsigned n) { for (unsigned i = 0; i <= n; i++) d[i] = a[i] ^ 0x55; }
NI void le_l(long *d, const long *a, long n) { for (long i = 0; i <= n; i++) d[i] = a[i] - 7; }
NI void le_s(int *d, const int *a, int s, int n) { for (int i = s; i <= n; i++) d[i] = a[i] + i; }
NI int le_sum(const int *a, int n) { int s = 0; for (int i = 1; i <= n; i++) s += a[i]; return s; }
/* (pointers moved by the bound: the rounds index them near INT_MAX, UINT_MAX) */
NI void le_far(int *q, const int *b, int s, int n) { for (int i = s; i <= n; i++) q[i] = b[i] + 2; }
NI void le_ufar(int *q, const int *b, unsigned s, unsigned n) { for (unsigned i = s; i <= n; i++) q[i] = b[i] + 2; }
NI void ne_i(int *d, const int *a, int n) { for (int i = 0; i != n; i++) d[i] = a[i] * 5; }
NI void ne_s(int *d, const int *a, int s, int n) { for (int i = s; i != n; i++) d[i] = a[i] - 1; }
NI void ne_u(uint8_t *d, const uint8_t *a, unsigned n) { for (unsigned i = 0; i != n; i++) d[i] = (uint8_t)(a[i] + 9); }
NI void rev_i(int *d, const int *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = a[i] + 1; }
NI void rev_gt(int *d, const int *a, int n, int lo) { for (int i = n; i > lo; i--) d[i] = a[i] * 7; }
NI void rev_ge(int *d, const int *a, int n, int lo) { for (int i = n; i >= lo; i--) d[i] = a[i] - 3; }
NI void rev_l(long *d, const long *a, long n) { for (long i = n - 1; i >= 0; i--) d[i] = a[i] << 2; }
NI void rev_ul(long *d, const long *a, unsigned long n, unsigned long lo) { for (unsigned long i = n; i > lo; i--) d[i] = a[i] + 1; }
NI void rev_uge(unsigned *d, const unsigned *a, unsigned n, unsigned lo) { for (unsigned i = n; i >= lo; i--) d[i] = a[i] | 1; }
NI void rev_ne(int *d, const int *a, int n, int lo) { for (int i = n; i != lo; i--) d[i] = a[i] ^ 0x3c; }
NI void rev_iv(int *d, const int *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = a[i] + i; }
NI void rev_dec(unsigned *d, const unsigned *a, unsigned n) { while (n-- > 0) d[n] = a[n] * 9; }
NI void rev_far(int *q, const int *b, int s, int lo) { for (int i = s; i >= lo; i--) q[i] = b[i] + 2; }
NI void rev_b(uint8_t *d, const uint8_t *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = (uint8_t)(a[i] + 3); }
NI void rev_w(long *d, const int *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = (long)a[i] * 3; }
NI void rev_f(float *d, const float *a, int n) { for (int i = n - 1; i >= 0; i--) d[i] = a[i] * 2.0f - 1.0f; }
NI void rev_if(int *d, const int *a, int n) { for (int i = n - 1; i >= 0; i--) if (a[i] > 0) d[i] = a[i]; }
NI int rev_pt(const struct pt *p, int n) { int s = 0; for (int i = n - 1; i >= 0; i--) s += p[i].y; return s; }
NI int rev_sum(const int *a, int n) { int s = 0; for (int i = n - 1; i >= 0; i--) s += a[i]; return s; }
NI unsigned rev_red(const unsigned *a, int n, unsigned *o, unsigned *x)
{
    unsigned s = ~0u, t = 0, u = 0;
    for (int i = n - 1; i >= 0; i--)
        s &= a[i] | 3, t |= a[i] & 0x70, u ^= a[i];
    *o = t, *x = u;
    return s;
}
NI long rev_cnt(const int *a, int k, int n) { long c = 0; for (int i = n - 1; i >= 0; i--) c += a[i] > k; return c; }
NI void pw_ge(int *d, const int *s, unsigned n) { while (n >= 1) { *d++ = *s++ * 2; n--; } }
NI int pw_ge4(const uint8_t *s, unsigned long n) { int t = 0; while (n >= 4) { t += *s; s += 4; n -= 4; } return t; }
NI void pw_sge(int *d, const int *s, int n) { for (int k = n; k >= 3; k--) *d++ = *s++ - 5; }
NI int pw_sle(const uint8_t *s, int k0) { int t = 0; for (int k = k0; k <= 100; k += 2) { t ^= *s; s += 2; } return t; }
NI void rev_up(int *a, long n) { for (long i = n - 1; i >= 0; i--) a[i + 1] = a[i]; }
NI void rev_dn(int *a, long n) { for (long i = n - 1; i >= 0; i--) a[i] = a[i + 1] + 1; }

#define N 300
static int A[N + 8], D[N + 8], E[N + 8];
static unsigned U[N], UD[N];
static long LA[N], LD[N];
static uint8_t B8[N], D8[N];
static float F[N], FD[N];
static struct pt P[N];
static uint64_t h;
static void mix(uint64_t x) { h = (h ^ x) * 0x100000001b3ULL; }
static void mixa(const void *p, int bytes)
{
    const unsigned char *b = p;
    for (int i = 0; i < bytes; i++)
        mix(b[i]);
}

static void fill(int n)
{
    for (int i = 0; i < N + 8; i++)
        A[i] = (i * 37 + n) % 101 - 50, D[i] = -i, E[i] = i * 3;
    for (int i = 0; i < N; i++) {
        U[i] = ~(1u << (i % 31)) ^ (unsigned)n, UD[i] = (unsigned)i;
        LA[i] = (long)i * 100003 - n, LD[i] = 0;
        B8[i] = (uint8_t)(i * 7 + n), D8[i] = (uint8_t)i;
        F[i] = (float)i * 0.25f - 3.0f, FD[i] = 0;
        P[i].x = i, P[i].y = n - i;
    }
}

int main(void)
{
    static const int ns[] = { -2, -1, 0, 1, 2, 3, 6, 7, 8, 9, 15, 16, 17, 23, 30, 31, 32, 33, 47, 63, 64, 65, 100, 250 };
    for (unsigned t = 0; t < sizeof ns / sizeof ns[0]; t++) {
        int n = ns[t], un = n < 0 ? 0 : n;
        h = 0;
        fill(n);
        le_i(D, A, n - 1), mixa(D, sizeof D);
        le_u(D, A, (unsigned)un), mixa(D, sizeof D);
        if (n > 0)
            le_u(D, A, (unsigned)un - 1), mixa(D, sizeof D);
        le_l(LD, LA, n - 1), mixa(LD, sizeof LD);
        le_s(D, A, 3, n), mixa(D, sizeof D);
        le_s(D, A, un, 40), mixa(D, sizeof D);
        mix((uint64_t)le_sum(A, n));
        /* (q[i] for i from INT_MAX - un to INT_MAX - 1: D[0] on) */
        le_far(D - (INT_MAX - un), A - (INT_MAX - un), INT_MAX - un, INT_MAX - 1), mixa(D, sizeof D);
        le_ufar(D - (UINT_MAX - un), A - (UINT_MAX - un), UINT_MAX - un, UINT_MAX - 1), mixa(D, sizeof D);
        ne_i(D, A, un), mixa(D, sizeof D);
        ne_s(D, A, 5, un > 5 ? un : 5), mixa(D, sizeof D);
        ne_u(D8, B8, (unsigned)un), mixa(D8, sizeof D8);
        fill(n);
        rev_i(D, A, n), mixa(D, sizeof D);
        rev_gt(D, A, un, 4), mixa(D, sizeof D);
        rev_gt(D, A, un, -1), mixa(D, sizeof D);
        rev_ge(D, A, un, 2), mixa(D, sizeof D);
        rev_ge(D, A, 40, un), mixa(D, sizeof D);
        rev_l(LD, LA, n), mixa(LD, sizeof LD);
        rev_ul(LD, LA, (unsigned long)un, 3), mixa(LD, sizeof LD);
        rev_uge(UD, U, (unsigned)un, 1), mixa(UD, sizeof UD);
        rev_uge(UD, U, (unsigned)un, 5), mixa(UD, sizeof UD);
        rev_ne(D, A, un, 0), mixa(D, sizeof D);
        rev_iv(D, A, n), mixa(D, sizeof D);
        rev_ne(D, A, un > 17 ? un : 17, 17), mixa(D, sizeof D);
        rev_dec(UD, U, (unsigned)un), mixa(UD, sizeof UD);
        /* (q[i] for i from INT_MIN + un - 1 down to INT_MIN + 1) */
        if (un >= 1)
            rev_far(D - (INT_MIN + 1L), A - (INT_MIN + 1L), INT_MIN + un - 1, INT_MIN + 1), mixa(D, sizeof D);
        rev_b(D8, B8, n), mixa(D8, sizeof D8);
        rev_w(LD, A, n), mixa(LD, sizeof LD);
        rev_f(FD, F, n), mixa(FD, sizeof FD);
        fill(n);
        rev_if(D, A, n), mixa(D, sizeof D);
        mix((uint64_t)rev_pt(P, n));
        mix((uint64_t)rev_sum(A, n));
        {
            unsigned o, x, s = rev_red(U, n, &o, &x);
            mix(s), mix(o), mix(x);
        }
        mix((uint64_t)rev_cnt(A, 7, n));
        pw_ge(D, A, (unsigned)un), mixa(D, sizeof D);
        mix((uint64_t)pw_ge4(B8, (unsigned long)un));
        pw_sge(D, A, un), mixa(D, sizeof D);
        mix((uint64_t)pw_sle(B8, 100 - un));
        mix((uint64_t)pw_sle(B8, 101 - un));
        rev_up(E, un), mixa(E, sizeof E);
        fill(n);
        rev_dn(E, un), mixa(E, sizeof E);
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    return 0;
}
