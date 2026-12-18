/* A vector literal of one variable in each element: the variable splat
   once (vpbroadcastd, vpbroadcastq, vbroadcastss at AVX2; pshufd,
   shufps below), not stored element by element. Ints, floats, chars,
   doubles, 128 and 256 bits; a literal of two variables and a volatile's
   kept element by element. The expected output is gcc's. */
#include <stdio.h>

typedef int v8i __attribute__((vector_size(32)));
typedef int v4i __attribute__((vector_size(16)));
typedef float v8f __attribute__((vector_size(32)));
typedef float v4f __attribute__((vector_size(16)));
typedef double v4d __attribute__((vector_size(32)));
typedef long v2l __attribute__((vector_size(16)));
typedef unsigned char v16b __attribute__((vector_size(16)));

#define NI __attribute__((noinline)) static

NI v8i s8i(int x) { return (v8i){ x, x, x, x, x, x, x, x }; }
NI v4i s4i(int x) { return (v4i){ x, x, x, x }; }
NI v4f s4f(float x) { return (v4f){ x, x, x, x }; }
NI v8f s8f(float x) { return (v8f){ x, x, x, x, x, x, x, x }; }
NI v4d s4d(double x) { return (v4d){ x, x, x, x }; }
NI v2l s2l(long x) { return (v2l){ x, x }; }
NI v16b s16b(unsigned char x) { return (v16b){ x, x, x, x, x, x, x, x, x, x, x, x, x, x, x, x }; }
NI v4i two(int x, int y) { return (v4i){ x, y, x, y }; }
NI v4i conv(short x) { return (v4i){ x, x, x, x }; }
NI v4i vol(volatile int *p) { volatile int x = *p; return (v4i){ x, x, x, x }; }
NI v4i addk(v4i a, int k) { return a + (v4i){ k, k, k, k }; }

int main(void)
{
    int i, z = -7;
    v8i a = s8i(-3);
    v4i b = s4i(0x7fffffff), c = two(1, 2), d = conv(-2), e = vol(&z), f = addk(c, 10);
    v4f g = s4f(1.5f);
    v8f h = s8f(-0.0f);
    v4d j = s4d(2.25);
    v2l l = s2l(-1L << 40);
    v16b m = s16b(200);
    for (i = 0; i < 8; i++)
        printf("%d %g ", a[i], (double)h[i]);
    printf("\n");
    for (i = 0; i < 4; i++)
        printf("%d %d %d %d %d %g %g\n", b[i], c[i], d[i], e[i], f[i], (double)g[i], j[i]);
    printf("%ld %ld\n", l[0], l[1]);
    for (i = 0; i < 16; i++)
        printf("%d ", m[i]);
    printf("\n");
    return 0;
}
