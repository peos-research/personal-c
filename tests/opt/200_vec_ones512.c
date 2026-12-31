/* A 64-byte vector of ones that the optimizer makes itself (here of the sign
   bits of a negation, and of a constant): with AVX-512 its instruction had
   no second operand and was written as one of memory, beyond the frame. */
#include <stdio.h>

typedef float f64 __attribute__((vector_size(64)));
typedef int s64 __attribute__((vector_size(64)));
typedef long long d64 __attribute__((vector_size(64)));

__attribute__((noinline)) void minus(f64 *to, const f64 *x, d64 *s, int a)
{
    d64 v = *s >> 51;
    f64 m = -*x;
    m = m * (float)(a & 7) + 3.0f;
    m[0] += v[0] < 5 ? 3 : 1;
    *to = m;
    *s = v;
}

__attribute__((noinline)) void ones(s64 *to, const s64 *x)
{
    static const s64 all = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
    s64 v = *x ^ all;
    to[0] = v;
    to[1] = (*x & all) - all;
    to[2] = all;
}

int main(void)
{
    f64 x, r;
    d64 s;
    s64 y, z[3];
    int bad = 0;
    for (int i = 0; i < 16; i++)
        x[i] = i * 3 - 8, y[i] = i * 77777777;
    for (int i = 0; i < 8; i++)
        s[i] = (long long)i << 52;
    minus(&r, &x, &s, 13);
    for (int i = 0; i < 16; i++)
        if (r[i] != -(i * 3 - 8) * 5 + 3 + (i ? 0 : 3))
            printf("minus: element %d is %g\n", i, r[i]), bad++;
    for (int i = 0; i < 8; i++)
        if (s[i] != i * 2)
            printf("shift: element %d is %lld\n", i, s[i]), bad++;
    ones(z, &y);
    for (int i = 0; i < 16; i++)
        if (z[0][i] != ~(i * 77777777) || z[1][i] != i * 77777777 + 1 || z[2][i] != -1)
            printf("ones: element %d is %d, %d, %d\n", i, z[0][i], z[1][i], z[2][i]), bad++;
    printf("%d wrong\n", bad);
    return 0;
}
