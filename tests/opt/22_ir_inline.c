/* -fopt-irinline: calls of small static functions copied in (several
   returns, float arguments and results, two results, an inlined function
   calling another, arguments not used) */
#include <stdio.h>

static int clampi(int x, int lo, int hi)
{
    if (x < lo)
        return lo;
    if (x > hi)
        return hi;
    return x;
}

static double lerp(double a, double b, float t) { return a + (b - a) * t; }

typedef struct { long q, r; } QR;
static QR divmod(long a, long b) { QR x = { a / b, a % b }; return x; }

static unsigned rotl(unsigned w, int c) { return (w << c) | (w >> (32 - c)); }
static unsigned mix(unsigned a, unsigned b) { return rotl(a ^ b, 7) + b; }
static int first(int a, int b, int c) { (void)b; (void)c; return a; }

int main(void)
{
    int i, s = 0;
    unsigned h = 1;
    double d = 0;
    long q = 0, r = 0;
    for (i = -50; i < 150; i++)
        s += clampi(i, 0, 100) + first(i, s, 3);
    for (i = 0; i < 10; i++)
        d += lerp(i, i * 2, 0.25f);
    for (i = 1; i < 40; i++) {
        QR x = divmod(1000 + i, i);
        q += x.q, r += x.r;
    }
    for (i = 0; i < 100; i++)
        h = mix(h, (unsigned)i * 2654435761u);
    printf("%d %.3f %ld %ld %u\n", s, d, q, r, h);
    return 0;
}
