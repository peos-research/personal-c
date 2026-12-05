/* -fopt-ir: a memcpy of 1, 2, 4 or 8 bytes is a load and a store
   (ir_small_memcpy), so a float whose bits it copies becomes a floating
   variable: float and double bits, a struct of 8 bytes, the result used,
   a size that is not constant (a call) */
#include <stdio.h>
#include <string.h>

struct two { short a, b; int c; };

static unsigned __attribute__((noinline)) fbits(int n)
{
    float s = 0.5f;
    unsigned h = 0, bits;
    for (int i = 0; i < n; i++) {
        s = s * 1.5f + (float)i;
        memcpy(&bits, &s, 4);
        h = h * 31 + bits;
    }
    return h;
}

static unsigned long long __attribute__((noinline)) dbits(double d)
{
    unsigned long long u;
    char *p = memcpy(&u, &d, 8);
    return u ^ (unsigned long long)(p == (char *)&u);
}

static int __attribute__((noinline)) pair(int x)
{
    struct two t = { (short)x, (short)(x * 2), x * 3 }, u;
    unsigned char c = (unsigned char)x, e;
    memcpy(&u, &t, sizeof t);
    memcpy(&e, &c, 1);
    return u.a + u.b + u.c + e;
}

static int __attribute__((noinline)) sized(int n)
{
    char a[16] = "abcdefghijklmno", b[16] = { 0 };
    memcpy(b, a, (size_t)n);
    return b[0] + b[n - 1];
}

int main(void)
{
    printf("%u %llx %d %d\n", fbits(50), dbits(3.25), pair(7), sized(5));
    return 0;
}
