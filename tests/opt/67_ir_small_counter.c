/* An int counter from a value in [0, 2^31 - 1], stepping by one under
   i < n (ir_small, IR.6): its sign extension is the counter, for any n,
   up to n = INT_MAX (the last i + 1 made under the test is INT_MAX, no
   wrap). Counters that must keep their extension: one from a negative
   start, one tested on i + 1 at the head, one that steps by two, an
   unsigned one. The expected output is gcc's. */
#include <stdio.h>
#include <limits.h>

static long sink[64];

__attribute__((noinline)) static long upto(int from, int n)
{
    long s = 0;
    for (int i = from; i < n; i++) {
        long w = i;                 /* (sign-extended: the counter) */
        s += w;
        sink[i & 63] += w;
    }
    return s;
}

__attribute__((noinline)) static long neg(int from, int n)
{
    long s = 0;
    for (int i = from; i < n; i++)
        s = s * 3 + (long)i;
    return s;
}

__attribute__((noinline)) static long ahead(int n)
{
    long s = 0;
    int i = 0;
    while (i + 1 < n) {             /* (the test reads i + 1) */
        s += (long)(i + 1);
        i++;
    }
    return s + i;
}

__attribute__((noinline)) static long by2(int from, int n)
{
    long s = 0;
    for (int i = from; i < n; i += 2)
        s += (long)i;
    return s;
}

__attribute__((noinline)) static long uns(unsigned from, unsigned n)
{
    long s = 0;
    for (unsigned i = from; i < n; i++)
        s += (long)(int)i;
    return s;
}

int main(void)
{
    long h = 0;
    h = h * 31 + upto(0, 100);
    h = h * 31 + upto(INT_MAX - 9, INT_MAX);
    h = h * 31 + upto(5, 3);
    h = h * 31 + neg(-20, 7);
    h = h * 31 + neg(INT_MIN, INT_MIN + 5);
    h = h * 31 + ahead(50);
    h = h * 31 + ahead(INT_MIN);
    h = h * 31 + by2(INT_MAX - 8, INT_MAX);
    h = h * 31 + uns(2147483640u, 2147483650u);
    for (int k = 0; k < 64; k++)
        h = h * 7 + sink[k];
    printf("%ld\n", h);
    return 0;
}
