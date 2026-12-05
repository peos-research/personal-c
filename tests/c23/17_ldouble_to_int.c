/* long double to int converts without rounding to double first
   (304.999...L became 305 through double) */
#include <stdio.h>

static int f(long double x) { return x; }

int main(void)
{
    volatile long double a = 304.99L;
    long double s = 11 + 22;
    s += (long double)2.3; s += 123; s += 33; s += 4.5; s += 5.6; s += 6.7;
    s += 7.8; s += 78; s += (long double)11.1;
    printf("%d %d %d %d\n", (int)a, f(a), (int)s, (int)-s);
    return 0;
}
