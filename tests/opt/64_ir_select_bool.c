/* A select of 1 or 0 on a value known to be 0 or 1 (ir_known_bits): c ? 1 : 0
   is c, c ? 0 : 1 is c ^ 1. Conditions of every width and sign, a bool kept
   in a variable, one read again after the select, and selects whose arms are
   not 0/1 or whose condition is not a bool, which must stay. The expected
   output is gcc's. */
#include <stdio.h>

__attribute__((noinline)) static long f(long a, long b, int c, unsigned char d)
{
    long r = 0;
    int lt = a < b;
    r += lt ? 1 : 0;
    r = r * 3 + (lt ? 0 : 1);
    r = r * 3 + ((c & 1) ? 1 : 0);
    r = r * 3 + ((d > 7) ? 0 : 1);
    r = r * 3 + (c ? 1 : 0);              /* (c not a bool: stays) */
    r = r * 3 + ((c & 2) ? 1 : 0);        /* (0 or 2: stays) */
    r = r * 3 + (lt ? 2 : 0);             /* (not 0/1 arms) */
    r = r * 3 + (lt ? -1 : 0);
    r = r * 3 + lt;
    _Bool e = (a ^ b) < 0;
    r = r * 3 + (e ? 0 : 1) + (e ? 1 : 0) * 5;
    return r;
}

int main(void)
{
    long h = 0;
    for (long a = -3; a < 4; a++)
        for (long b = -3; b < 4; b++)
            for (int c = 0; c < 5; c++)
                h = h * 31 + f(a, b, c - 1, (unsigned char)(a * 5 + b + c));
    printf("%ld\n", h);
    return 0;
}
