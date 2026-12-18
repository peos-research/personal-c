/* long double to an integer where the level has SSE3: x87's fisttp, the
   store that truncates whatever the rounding mode (fisttpl to int,
   fisttpll to long long, long and unsigned int; unsigned long long by
   the helper); below SSE3 the helper __fixxfdi. Over values near the
   ends, halves either side of 0, 304.9999999999999999L (305.0 through
   double). The expected output is gcc's. */
#include <stdio.h>

#define NI __attribute__((noinline)) static

NI int toi(long double a) { return (int)a; }
NI long tol(long double a) { return (long)a; }
NI unsigned tou(long double a) { return (unsigned)a; }
NI long long toll(long double a) { return (long long)a; }
NI short tos(long double a) { return (short)a; }
NI long sum(const long double *p, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++)
        s += (long)p[i] + (int)(p[i] * 2);
    return s;
}

int main(void)
{
    static const long double v[] = { 0.0L, -0.0L, 0.5L, -0.5L, 1.5L, -1.5L, 2.999L, -2.999L,
                                     304.9999999999999999L, 2147483647.0L, -2147483648.0L,
                                     4294967295.0L, 9223372036854775807.0L / 2, -1e18L, 12345.678L };
    int n = (int)(sizeof v / sizeof *v);
    for (int i = 0; i < n; i++) {
        long double a = v[i];
        printf("%d %ld %lld %d", a >= -2147483648.0L && a <= 2147483647.0L ? toi(a) : 0, tol(a), toll(a),
               a > -32768 && a < 32768 ? tos(a) : 0);
        printf(" %u\n", a >= 0 && a <= 4294967295.0L ? tou(a) : 0);
    }
    printf("%ld\n", sum(v, 9));
    return 0;
}
