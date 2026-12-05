/* The shapes optimizers get wrong, one of each,
   for every flag set of the Makefile: aliasing through pointers, volatile,
   setjmp/longjmp with locals, signed and unsigned edges of index arithmetic,
   loops with continue and break, deep expressions, small static functions
   and their address. The expected output is gcc's. */
#include <stdio.h>
#include <setjmp.h>
#include <limits.h>

static int add(int a, int b) { return a + b; }
static int (*addp)(int, int) = add;

static int alias(int *p, int *q)
{
    *p = 1;
    *q = 2;
    return *p;          /* 2 when p == q */
}

static jmp_buf jb;

static void jump(int v)
{
    longjmp(jb, v);
}

static long deep(long a, long b, long c, long d, long e, long f)
{
    return ((a + b) * (c - d) ^ (e | f)) + ((a * c) - (b * d)) * ((e + f) - (a - c))
        + (((a ^ b) & (c | d)) << 2) - ((e * e) % 7 + (f * f) / 3);
}

int main(void)
{
    int a[16], i, s = 0, x = 5;
    unsigned u = 0;
    volatile int v = 0;
    volatile int kept = 1;
    signed char sc = -1;

    for (i = 0; i < 16; i++)
        a[i] = i * i - 7;
    for (i = 0; i < 16; i++) {
        if (i == 3)
            continue;
        if (a[i] > 150)
            break;
        s += a[i];
    }
    printf("loop %d %d\n", s, i);

    i = 15;
    while (i >= 0) {
        s ^= a[i] << (i & 7);
        i -= 2;
    }
    printf("while %d\n", s);

    i = 0;
    do {
        u += (unsigned)a[i & 15];
    } while (++i < 40);
    printf("do %u\n", u);

    /* index arithmetic at its edges */
    i = 15;
    printf("index %d %d %d\n", a[i], *(a + i - 15), a[(unsigned char)(sc & 15)]);
    printf("edges %d %u %d %ld\n", INT_MIN / -INT_MAX, UINT_MAX + 1u,
           -(INT_MIN + 1), (long)INT_MAX + 1);

    printf("alias %d %d\n", alias(&x, &x), alias(&x, &s));

    for (i = 0; i < 3; i++)
        v += i;
    printf("volatile %d\n", v);

    if (setjmp(jb) == 0) {
        kept = 2;
        jump(7);
    }
    printf("setjmp %d\n", kept);

    printf("deep %ld\n", deep(3, -5, 11, 17, -23, 29));
    printf("calls %d %d\n", add(2, 3), addp(4, 5));
    return 0;
}
