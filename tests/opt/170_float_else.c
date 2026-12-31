/* Loops whose `else` side is taken where a floating comparison fails, NaNs
   among the values: not (a > b) is not a <= b (found by vgen 34756491, wrong
   at x86-64-v3). Each is compared with itself over a volatile counter. */
#include <stdio.h>
#include <string.h>

enum { MAX = 80 };
static float fa[MAX], fb[MAX], f1[MAX], f2[MAX];
static double da[MAX], db[MAX], d1[MAX], d2[MAX];
static int i1[MAX], i2[MAX];
static int bad;

#define FN static __attribute__((noinline)) void

/* both stores under one comparison; one alone; the other's width; a value */
#define LOOPS(name, OP) \
FN name##_ff(volatile int *v, float *d, float *e, const float *a, const float *b, float k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) if (a[*v] OP b[*v]) d[*v] = k; else e[*v] = k; } \
  else for (i = 0; i < n; i++) if (a[i] OP b[i]) d[i] = k; else e[i] = k; } \
FN name##_dd(volatile int *v, double *d, double *e, const double *a, const double *b, double k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) if (a[*v] OP b[*v]) d[*v] = k; else e[*v] = k; } \
  else for (i = 0; i < n; i++) if (a[i] OP b[i]) d[i] = k; else e[i] = k; } \
FN name##_df(volatile int *v, double *d, float *e, const float *a, const double *b, double k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) if (a[*v] OP a[*v]) d[*v] = k > a[*v] ? b[*v] : k; else e[*v] = (float)k; } \
  else for (i = 0; i < n; i++) if (a[i] OP a[i]) d[i] = k > a[i] ? b[i] : k; else e[i] = (float)k; } \
FN name##_not(volatile int *v, int *d, const float *a, const float *b, int k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) if (!(a[*v] OP b[*v])) d[*v] = k; } \
  else for (i = 0; i < n; i++) if (!(a[i] OP b[i])) d[i] = k; } \
FN name##_val(volatile int *v, int *d, const double *a, const double *b, int k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) d[*v] = !(a[*v] OP b[*v]) + k; } \
  else for (i = 0; i < n; i++) d[i] = !(a[i] OP b[i]) + k; } \
FN name##_sel(volatile int *v, float *d, const float *a, const float *b, float k, int n) \
{ int i; if (v) { for (*v = 0; *v < n; ++*v) d[*v] = !(a[*v] OP b[*v]) ? k : b[*v]; } \
  else for (i = 0; i < n; i++) d[i] = !(a[i] OP b[i]) ? k : b[i]; }
LOOPS(lt, <)
LOOPS(le, <=)
LOOPS(gt, >)
LOOPS(ge, >=)
LOOPS(eq, ==)
LOOPS(ne, !=)

static void zero(void)
{
    memset(f1, 0, sizeof f1), memset(f2, 0, sizeof f2), memset(d1, 0, sizeof d1), memset(d2, 0, sizeof d2);
    memset(i1, 0, sizeof i1), memset(i2, 0, sizeof i2);
}

static unsigned long long sum(void)
{
    const void *p[] = { f1, f2, d1, d2, i1, i2 };
    static const int n[] = { sizeof f1, sizeof f2, sizeof d1, sizeof d2, sizeof i1, sizeof i2 };
    unsigned long long h = 1469598103934665603ull;
    volatile int k, j;
    for (k = 0; k < 6; k++)
        for (j = 0; j < n[k]; j++)
            h = (h ^ ((const unsigned char *)p[k])[j]) * 1099511628211ull;
    return h;
}

#define CHECK(what, call) do { \
    volatile int count, *v; \
    unsigned long long x, y; \
    zero(), v = 0, call, x = sum(); \
    zero(), v = &count, call, y = sum(); \
    if (x != y) bad++, printf("%s: wrong at length %d\n", what, n); } while (0)

#define ALL(name) do { \
    CHECK(#name " ff", name##_ff(v, f1, f2, fa, fb, 1.5f, n)); \
    CHECK(#name " dd", name##_dd(v, d1, d2, da, db, 1.5, n)); \
    CHECK(#name " df", name##_df(v, d1, f2, fa, db, 1.5, n)); \
    CHECK(#name " not", name##_not(v, i1, fa, fb, 7, n)); \
    CHECK(#name " val", name##_val(v, i1, da, db, 7, n)); \
    CHECK(#name " sel", name##_sel(v, f1, fa, fb, 1.5f, n)); } while (0)

int main(void)
{
    static const double some[] = { 1, -2, 0, 2.5, 1.5, -0.0, 3 };
    int i, n;
    for (i = 0; i < MAX; i++) {
        double x = some[i % 7], y = some[i * 3 % 5];
        if (i % 3 == 1)
            x = __nan__;
        if (i % 7 == 3)
            y = __nan__;
        fa[i] = (float)x, da[i] = x, fb[i] = (float)y, db[i] = y;
    }
    for (n = 0; n <= 40; n++) {
        ALL(lt);
        ALL(le);
        ALL(gt);
        ALL(ge);
        ALL(eq);
        ALL(ne);
    }
    printf("else: %d wrong\n", bad);
    return bad != 0;
}
