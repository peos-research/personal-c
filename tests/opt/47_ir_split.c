/* Values across calls in caller-saved registers (PECC-IR.md IR.13,
   -fopt-irregs): a value that crosses one to three calls made in no loop
   is stored to its slot before each and loaded after; integers and
   floating values, calls with every argument register taken, a callee
   through a pointer, varargs, a call's result beside a value kept across
   it, calls in a loop (callee-saved registers or slots, as before) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>

static volatile int sink;

__attribute__((noinline)) static long clobber(long a, long b, long c, long d, long e, long f)
{
    /* writes every caller-saved register it can */
    long r = a ^ b ^ c ^ d ^ e ^ f;
    sink = (int)r;
    return r * 3;
}

__attribute__((noinline)) static double fclobber(double a, double b, double c, double d)
{
    double r = a * b - c / (d + 1.0);
    sink = (int)r;
    return r;
}

__attribute__((noinline)) static long sum_va(int n, ...)
{
    va_list ap;
    long s = 0;
    va_start(ap, n);
    for (int i = 0; i < n; i++)
        s = s * 31 + va_arg(ap, long);
    va_end(ap);
    return s;
}

struct buf { char *p; size_t n, cap; };

/* an interface compiler's bput: s across realloc only on the growing path */
__attribute__((noinline)) static void put(struct buf *b, const void *s, size_t n)
{
    if (b->n + n + 1 > b->cap) {
        b->cap = (b->n + n + 1) * 2 + 64;
        char *q = realloc(b->p, b->cap);
        if (!q)
            exit(1);
        b->p = q;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}

__attribute__((noinline)) static long one(long x, long y, int k)
{
    long t = x * 7 + y;
    if (k & 1)
        t ^= clobber(x, y, t, 4, 5, 6);
    return t + x - y;
}

__attribute__((noinline)) static long three(long x, long y, int k)
{
    long t = x - y, u = x * y;
    if (k & 1)
        u += clobber(t, u, 1, 2, 3, 4);
    if (k & 2)
        t ^= clobber(u, t, x, y, 7, 8);
    if (k & 4)
        u -= sum_va(4, t, u, x, y);
    return t * 3 + u + x + y;
}

__attribute__((noinline)) static double fl(double a, double b, int k)
{
    double s = a * 1.5 + b, t = a - b;
    if (k)
        s += fclobber(s, t, a, b);
    return s * t + a;
}

static long (*fp)(long, long, long, long, long, long) = clobber;

__attribute__((noinline)) static long ptr_call(long x, int k)
{
    long a = x + 1, b = x + 2;
    if (k)
        a += fp(b, a, x, 1, 2, 3);
    return a * b;
}

/* in a loop: as before */
__attribute__((noinline)) static long looped(long x, int n)
{
    long s = x, t = x * 3;
    for (int i = 0; i < n; i++) {
        if (i & 1)
            s += clobber(s, t, i, 1, 2, 3);
        t ^= s >> 3;
    }
    return s + t;
}

int main(void)
{
    struct buf b = { 0 };
    for (int i = 0; i < 300; i++) {
        char w[32];
        int n = snprintf(w, sizeof w, "word%d,", i);
        put(&b, w, (size_t)n);
    }
    unsigned long h = 0;
    for (size_t i = 0; i < b.n; i++)
        h = h * 131 + (unsigned char)b.p[i];
    printf("put %zu %lx\n", b.n, h);
    free(b.p);
    for (int k = 0; k < 8; k++)
        printf("one %ld three %ld ptr %ld\n", one(1000 + k, 37 - k, k), three(91 * k, 17 + k, k), ptr_call(k * 5, k & 1));
    printf("fl %.6f %.6f\n", fl(2.5, -1.25, 0), fl(2.5, -1.25, 1));
    printf("looped %ld\n", looped(12345, 50));
    return 0;
}
