/* IR.12's ir_fcmp_join: pecc compares floats once and jumps twice (jp,
   then the jcc); the IR makes it one comparison whose predicate includes
   "unordered". Every operator and its negation, in if, ?: and loop
   conditions, float and double, over NaN, infinities, zeros of both signs,
   equal, less and greater pairs: the branches gcc takes. */
#include <stdio.h>
#include <math.h>

#define OPS(T, NAME)                                                           \
    static unsigned NAME(T a, T b)                                             \
    {                                                                          \
        unsigned r = 0;                                                        \
        if (a < b) r |= 1;                                                     \
        if (a <= b) r |= 2;                                                    \
        if (a > b) r |= 4;                                                     \
        if (a >= b) r |= 8;                                                    \
        if (a == b) r |= 16;                                                   \
        if (a != b) r |= 32;                                                   \
        if (!(a < b)) r |= 64;                                                 \
        if (!(a <= b)) r |= 128;                                               \
        if (!(a > b)) r |= 256;                                                \
        if (!(a >= b)) r |= 512;                                               \
        if (!(a == b)) r |= 1024;                                              \
        if (!(a != b)) r |= 2048;                                              \
        r |= (a > b ? 1u : 0u) << 12;                                          \
        r |= (!(a >= b) ? 1u : 0u) << 13;                                      \
        if (a > b || a != a) r |= 1u << 14;                                    \
        if (a < b && b == b) r |= 1u << 15;                                    \
        return r;                                                              \
    }                                                                          \
    static int NAME##_loop(T a, T step, T lim)                                 \
    {                                                                          \
        int n = 0;                                                             \
        while (a > lim && n < 50) a -= step, n++;                              \
        while (!(a >= lim) && n < 100) a += step, n++;                         \
        return n;                                                              \
    }

OPS(double, opsd)
OPS(float, opsf)

int main(void)
{
    static const double v[] = { 0.0, -0.0, 1.0, -1.0, 2.5, INFINITY, -INFINITY, NAN, -NAN, 1e-310 };
    const int n = (int)(sizeof v / sizeof v[0]);
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++)
            printf("%04x%04x ", opsd(v[i], v[j]), opsf((float)v[i], (float)v[j]));
        printf("\n");
    }
    printf("loops %d %d %d %d %d\n", opsd_loop(10.0, 1.0, 0.5), opsd_loop(NAN, 1.0, 0.0),
           opsd_loop(-3.0, 0.5, 0.0), opsf_loop(10.0f, 1.0f, 0.5f), opsf_loop(NAN, 1.0f, 0.0f));
    return 0;
}
