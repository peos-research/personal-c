/* A branch on a == b or a != b of floats or doubles (fcmp oeq, une), the
   comparison read by the branch alone: two jumps on the flags (jne and
   jp, or jp and je), whichever way comes next, where the result was made
   with setne, setp and or and tested. NaN on either side or both, +0 and
   -0, infinities, equal and unequal values; the NaN test v != v. The
   expected output is gcc's. */
#include <stdio.h>
#include <math.h>

__attribute__((noinline)) static float fin(float v)
{
    if (v != v)
        return 0;
    if (v > 1e7f)
        return 1e7f;
    if (v < -1e7f)
        return -1e7f;
    return v;
}

__attribute__((noinline)) static int ne(double a, double b)
{
    if (a != b)
        return 3;
    return 7;
}

__attribute__((noinline)) static int eq(double a, double b)
{
    int r = 1;
    if (a == b)
        r += 10;
    else
        r += 100;
    return r;
}

__attribute__((noinline)) static long loop(const float *v, int n, float k)
{
    long r = 0;
    for (int i = 0; i < n; i++) {
        if (v[i] == k)
            r += i;
        if (v[i] != v[i])
            r -= 1000;
        else if (v[i] != k)
            r ^= i * 7;
    }
    return r;
}

int main(void)
{
    double d[] = { 0.0, -0.0, 1.0, -1.0, NAN, -NAN, INFINITY, -INFINITY, 1e300, 5e-324 };
    float fv[] = { 0.0f, -0.0f, 2.5f, NAN, 1e8f, -1e8f, INFINITY, 2.5f, -3.0f, NAN, 2.5f };
    long h = 0;
    int n = sizeof d / sizeof *d, m = sizeof fv / sizeof *fv;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            h = h * 31 + ne(d[i], d[j]) * 7 + eq(d[i], d[j]);
    for (int i = 0; i < m; i++)
        h = h * 31 + (long)fin(fv[i]);
    h = h * 31 + loop(fv, m, 2.5f);
    h = h * 31 + loop(fv, m, NAN);
    h = h * 31 + loop(fv, m, 0.0f);
    printf("%ld\n", h);
    return 0;
}
