/* A dense switch that only selects a constant: a table of values in
   .rodata (entries of 1, 2, 4 or 8 bytes, 4 sign-extended), with the
   values no case takes the default's, negative cases, a 64-bit and a char
   value, several labels on one case, the constant set in a variable and
   used after, a value read again after the switch, inside a loop, and
   shapes that are not one (two values that differ, a default that is not
   a constant with gaps, too sparse, too few). Every value around the cases
   is tried. The expected output is gcc's. */
#include <stdio.h>

__attribute__((noinline)) static int bytes(int x)
{
    switch (x) {
    case 0: return 11; case 1: return 27; case 2: return 3; case 3: return 99;
    case 4: return 5; case 5: return 61; case 6: return 7; case 7: return 81;
    default: return 200;
    }
}
__attribute__((noinline)) static int negs(int x)
{
    switch (x) {
    case -3: return -1; case -2: return -700; case -1: return 3; case 0: return 100000;
    case 1: return -5; case 2: return 6; case 4: return -100000;
    default: return 42;
    }
}
__attribute__((noinline)) static long longs(long x)
{
    switch (x) {
    case 10: return 0x123456789L; case 11: return -1; case 12: return 1L << 62;
    case 13: return 7; case 14: return -0x7fffffffL; case 16: return 0;
    default: return 3;
    }
}
__attribute__((noinline)) static unsigned short shorts(unsigned char c)
{
    switch (c) {
    case 'a': return 1000; case 'b': return 60000; case 'c': case 'd': return 3;
    case 'e': return 4; case 'g': return 9; case 'h': return 65535;
    default: return 0;
    }
}
__attribute__((noinline)) static int setvar(int x, int y)
{
    int r;
    switch (x) {
    case 3: r = 30; break;
    case 4: r = 41; break;
    case 5: r = 52; break;
    case 6: r = 63; break;
    case 7: r = 74; break;
    case 8: r = 85; break;
    default: r = -9; break;
    }
    return r * y + x;
}
/* every value a case: no default constant needed */
__attribute__((noinline)) static unsigned full(unsigned x, unsigned d)
{
    switch (x) {
    case 0: return 5; case 1: return 6; case 2: return 7; case 3: return 8; case 4: return 9;
    default: return d;
    }
}
/* in a loop */
__attribute__((noinline)) static long loop(const int *p, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++) {
        int v;
        switch (p[i] & 15) {
        case 1: v = 3; break; case 2: v = 1; break; case 3: v = 4; break; case 4: v = 1; break;
        case 5: v = 5; break; case 6: v = 9; break; case 8: v = 2; break; case 9: v = 6; break;
        default: v = 0; break;
        }
        s = s * 7 + v;
    }
    return s;
}
/* not one table of values */
__attribute__((noinline)) static int two(int x, int *o)
{
    int a, b;
    switch (x) {
    case 0: a = 1, b = 9; break; case 1: a = 2, b = 8; break; case 2: a = 3, b = 7; break;
    case 3: a = 4, b = 6; break; case 4: a = 5, b = 5; break; default: a = 0, b = 0; break;
    }
    *o = b;
    return a;
}
__attribute__((noinline)) static int gapdef(int x, int d)
{
    switch (x) {
    case 0: return 1; case 1: return 2; case 3: return 4; case 4: return 5; case 6: return 7;
    default: return d;
    }
}
__attribute__((noinline)) static int sparse(int x)
{
    switch (x) {
    case 0: return 1; case 100: return 2; case 200: return 3; case 300: return 4; case 400: return 5;
    default: return 0;
    }
}
__attribute__((noinline)) static int few(int x)
{
    switch (x) {
    case 0: return 1; case 1: return 2; case 2: return 3; case 3: return 4;
    default: return 0;
    }
}

int main(void)
{
    int x, o, p[64];
    long h = 0;
    for (x = -12; x < 30; x++) {
        h = h * 31 + bytes(x) + negs(x) * 3 + setvar(x, x + 2) + full((unsigned)x, 77) + two(x, &o) + o
            + gapdef(x, x * 5) + few(x);
        h = h * 31 + longs(x) + longs(x + 0x100000000L) + longs(-x);
    }
    for (x = 0; x < 300; x++)
        h = h * 31 + shorts((unsigned char)x);
    for (x = -10; x < 500; x += 7)
        h = h * 31 + sparse(x) + sparse(x - x % 100);
    for (x = 0; x < 64; x++)
        p[x] = x * 37 + (x >> 2);
    printf("%lx %lx\n", h, loop(p, 64));
    printf("%d %d %ld %d %d\n", bytes(7), negs(-3), longs(12), shorts('h'), setvar(8, 3));
    return 0;
}
