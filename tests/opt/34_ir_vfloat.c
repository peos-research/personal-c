/* -fopt-ir -fopt-irvector: floating sums under '#pragma omp simd
   reduction(+: ...)' only (they may then be added in any order: lanes of
   8 floats or 4 doubles, summed at the end); the values here are small
   integers and halves, exact in any order, so the output is gcc's; a sum
   of -0.0 alone stays -0.0; a pragma before another statement, or above
   the function, takes no loop */
#include <stdio.h>
#include <stdint.h>

static float __attribute__((noinline)) dot(const float *a, const float *b, int n)
{
    float s = 0;
#pragma omp simd reduction(+:s)
    for (int i = 0; i < n; i++)
        s += a[i] * b[i];
    return s;
}

static double __attribute__((noinline)) sumd(const double *a, long n, double s)
{
#pragma omp simd reduction(+:s)
    for (long i = 0; i < n; i++)
        s += a[i] - 0.5;
    return s;
}

static double __attribute__((noinline)) two(const double *a, const double *b, unsigned n, double *t)
{
    double s = 1, u = 0;
#pragma omp simd reduction(+:s, u)
    for (unsigned i = 0; i < n; i++) {
        s += a[i];
        u += a[i] * b[i] + 2.0;
    }
    *t = u;
    return s;
}

#pragma omp simd reduction(+:s)
static float __attribute__((noinline)) plain(const float *a, int n)
{
    float s = 0;
    for (int i = 0; i < n; i++)
        s += a[i];
    return s;
}

static float __attribute__((noinline)) notfor(const float *a, int n)
{
    float s = 0;
    int i = 0;
#pragma omp simd reduction(+:s)
    s += 1;
    for (; i < n; i++)
        s += a[i];
    return s;
}

int main(void)
{
    static float fa[100], fb[100], fz[37];
    static double da[90], db[90];
    double t;
    int i;
    for (i = 0; i < 100; i++)
        fa[i] = (float)(i % 13 - 6), fb[i] = (float)(i % 7) * 0.5f;
    for (i = 0; i < 90; i++)
        da[i] = (double)(i * 3 % 17) - 8.5, db[i] = (double)(i % 5);
    for (i = 0; i < 37; i++)
        fz[i] = -0.0f;
    printf("%g %g %g %g\n", dot(fa, fb, 100), dot(fa, fb, 7), dot(fa + 3, fb, 64), dot(fa, fb, 0));
    printf("%g %g\n", sumd(da, 90, 0.25), sumd(da + 1, 9, -1));
    printf("%g ", two(da, db, 90, &t));
    printf("%g\n", t);
    printf("%g %g\n", plain(fa, 100), notfor(fa, 100));
    {
        float z = dot(fz, fz, 37);
        double zs = sumd(da, 0, -0.0);
        printf("%d %d\n", (int)(*(uint32_t *)&z >> 31), (int)(*(uint64_t *)&zs >> 63));
    }
    return 0;
}
