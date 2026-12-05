/* -fopt-ir: loads of what stores before them wrote (ir_memfwd) and stores
   written over: two pointers to the same bytes, a narrower store into a
   wider value, overlapping and apart displacements, globals, a call
   between, a store that a later load reads through another pointer */
#include <stdio.h>
#include <string.h>

static unsigned g[4], h[4];

static void __attribute__((noinline)) touch(unsigned *p) { p[1] += 100; }

static unsigned __attribute__((noinline)) two(unsigned *p, unsigned *q)
{
    p[0] = 1;
    q[0] = 2;           /* p and q may be the same */
    return p[0] * 10 + q[0];
}

static unsigned __attribute__((noinline)) narrow(unsigned *p)
{
    unsigned char *b = (unsigned char *)p;
    p[0] = 0x11223344;
    b[1] = 0xff;        /* within p[0] */
    return p[0];
}

static unsigned __attribute__((noinline)) apart(unsigned *p)
{
    p[0] = 5, p[1] = 6;
    p[0] += p[1];
    p[1] = 7;
    p[0] += p[1];       /* 18 */
    p[1] = 8;           /* the 7 goes: written over before a read */
    return p[0] * 100 + p[1];
}

static unsigned __attribute__((noinline)) wide(unsigned long long *x, unsigned *y)
{
    *x = 0x0102030405060708ull;
    y[1] = 0xaabbccdd;  /* y may be inside x */
    return (unsigned)(*x >> 32);
}

static unsigned __attribute__((noinline)) globals(void)
{
    g[0] = 3, h[0] = 4;
    g[0] += h[0];
    touch(g);
    return g[0] * 1000 + g[1];
}

int main(void)
{
    unsigned a[4] = { 0 }, b[4] = { 0 };
    unsigned long long x = 0;
    printf("%u %u\n", two(a, a), two(a, b));
    printf("%x\n", narrow(a));
    printf("%u\n", apart(a));
    printf("%x %x\n", wide(&x, (unsigned *)&x), wide(&x, b));
    printf("%u\n", globals());
    memset(a, 0, sizeof a);
    a[2] = 9;
    printf("%u\n", apart(a + 1) + a[1]);
    return 0;
}
