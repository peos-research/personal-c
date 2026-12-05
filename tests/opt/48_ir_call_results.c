/* The IR's calls (x86_64-ir.c): a prototyped call's result only in the
   registers its type returns in, the others undefined after it, and its
   result moved where it lives (a float returned in xmm0 with rax and rdx
   undefined); a callee-saved register's or an unused xmm register's
   value at the entry undefined; a value in a slot read from a second
   register over a stretch with calls and a loop (xa_alt_regions); a
   scalar declared just below an object whose address is taken. The
   expected output is gcc's (-O0). */
#include <stdio.h>
#include <string.h>

__attribute__((noinline)) static float mulf(float a, float b) { return a * b; }
__attribute__((noinline)) static double addd(double a, double b) { return a + b; }
__attribute__((noinline)) static struct pair { double x, y; } both(double a) { struct pair p = { a, -a }; return p; }
__attribute__((noinline)) static long twice(long a) { return 2 * a; }
__attribute__((noinline)) static void touch(char *p, int n) { memset(p, n & 0x7f, 8); }

/* (Csmith's shape: results of calls the arguments of the next, the last
   one widened and compared) */
static float g_f = 1.25f;
static short g_s = 7;
static int chain(int n)
{
    int c = 0;
    for (int i = 0; i < n; i++) {
        float f = mulf(mulf(g_f, (float)i), mulf(g_f, (float)g_s));
        c += (double)mulf(f, (float)(g_s - i)) > 3.5;
        c += (double)mulf(mulf(f, 0.5f), (float)c) < -1.0;
        /* (a call's result the next's first argument, a short converted
           into xmm1 its second: cvtsi2ss keeps xmm1's upper bits, the
           undefined value after the call read) */
        c += (double)mulf(mulf(f, g_f), (float)g_s) > 1.0;
        c += (double)mulf(mulf(mulf(g_f, (float)g_s), (float)i), (float)(short)c) < 9.0;
        /* (the result joined with another value: in their register) */
        c += (double)(i & 1 ? mulf(f, 2.0f) : (i & 2 ? g_f : mulf(g_f, f))) > 4.0;
        c += (i & 4 ? mulf(f, f) : f) > (c & 1 ? mulf(g_f, (float)c) : 2.5f);
    }
    return c;
}

static double floats(int n)
{
    double s = 0;
    for (int i = 0; i < n; i++) {
        float f = mulf((float)i, 1.5f);
        short k = (short)(i * 3);
        float g = mulf(f, (float)k);
        s = addd(s, (double)f + g);
        struct pair p = both(s);
        s += p.x * 0.5 + p.y * 0.25;
    }
    return s;
}

/* a value read around calls in a loop */
static long around(char *buf, long n)
{
    long a = 1, b = 2;
    char *end = buf + 8;
    for (long i = 0; i < n; i++) {
        touch(buf, (int)a);
        a += twice(b) + buf[3] + (end - buf);
        b ^= a;
    }
    return a + b;
}

/* sf below sf_s: the pointer a value, the object memory */
struct frame { long a, b, c; };
static long frames(int n)
{
    struct frame f_s, *f = &f_s;
    long t = 0;
    f->a = n, f->b = 2 * n, f->c = 3;
    for (int i = 0; i < n; i++) {
        t += f->a + f->b * i + twice(f->c);
        if (i == 3)
            f = &f_s;
    }
    return t + f_s.a;
}

int main(void)
{
    char buf[16] = { 0 };
    printf("%a\n", floats(20));
    printf("%d\n", chain(30));
    printf("%ld\n", around(buf, 50));
    printf("%ld\n", frames(9));
    return 0;
}
