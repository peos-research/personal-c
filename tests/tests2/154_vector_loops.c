/* Loops the vectorizer makes (peccgen.c's loop_vectorize, at -O2): int,
   float, unsigned char, short and double elements, scalars and constants
   broadcast, compound assignments, a block of statements, counts that
   leave a remainder; and the arrays overlapping (in place, and shifted by
   one: the loop as written). The sum is gcc's. */
#include <stdio.h>
#include <string.h>

void add(int *restrict d, const int *a, const int *b, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] + b[i] * 3;
}

void saxpy(float *y, const float *x, float k, long n)
{
    for (long i = 0; i < n; i++)
        y[i] += k * x[i];
}

void blendish(unsigned char *d, const unsigned char *s, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        d[i] = (d[i] & 0xf0) | (s[i] >> 0 & 0x0f);
        d[i] ^= s[i];
    }
}

void shorts(short *d, const short *a, int n, short k)
{
    for (int i = 0; i < n; ++i)
        d[i] = -a[i] * k + (a[i] << 2);
}

void dbl(double *d, const double *a, int n)
{
    for (int i = 0; i < n; i += 1)
        d[i] = a[i] / 2.0 - d[i];
}

int main(void)
{
    static int d[103], a[103], b[103];
    static float y[77], x[77];
    static unsigned char cd[200], cs[200];
    static short sd[50], sa[50];
    static double dd[33], da[33];
    long sum = 0;
    for (int i = 0; i < 103; i++) a[i] = i * 7 - 50, b[i] = 1000 - i;
    for (int i = 0; i < 77; i++) x[i] = i * 0.25f, y[i] = 1.0f / (i + 1);
    for (int i = 0; i < 200; i++) cd[i] = i * 3, cs[i] = 255 - i;
    for (int i = 0; i < 50; i++) sa[i] = i * 100 - 2000;
    for (int i = 0; i < 33; i++) da[i] = i * 1.5, dd[i] = 3 - i;
    add(d, a, b, 103);
    saxpy(y, x, 0.75f, 77);
    blendish(cd, cs, 200);
    shorts(sd, sa, 50, 3);
    dbl(dd, da, 33);
    /* overlapping: in place and shifted by one (the loop as written) */
    add(a + 1, a, b, 100);
    add(b, b, b, 103);
    for (int i = 0; i < 103; i++) sum += d[i] * (i + 1) + a[i] + b[i];
    for (int i = 0; i < 77; i++) sum += (long)(y[i] * 1000);
    for (int i = 0; i < 200; i++) sum += cd[i] * i;
    for (int i = 0; i < 50; i++) sum += sd[i] * i;
    for (int i = 0; i < 33; i++) sum += (long)(dd[i] * 100);
    printf("%ld\n", sum);
    return 0;
}
