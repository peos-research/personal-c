/* A load read only by an extension from its width right after it: one
   movsx or movzx from memory (efuse), the load making nothing. Signed and
   unsigned bytes, halfwords and words with their high bit set, through a
   pointer, an index, a global and the frame, into values that live on
   and across calls; and loads whose extension is not next or not alone,
   which stay two. The expected output is gcc's. */
#include <stdio.h>

static signed char sb[8] = { -1, -128, 127, 5, -7, 0, 64, -64 };
static unsigned char ub[8] = { 255, 128, 127, 5, 249, 0, 64, 192 };
static short sh[4] = { -1, -32768, 32767, -300 };
static unsigned short uh[4] = { 65535, 32768, 32767, 65236 };
static int sw[4] = { -1, -2147483647 - 1, 2147483647, -5 };
static unsigned uw[4] = { 4294967295u, 2147483648u, 7, 4294967291u };

__attribute__((noinline)) static long id(long x)
{
    return x;
}

__attribute__((noinline)) static long mix(const signed char *p, int i, long k)
{
    long a = p[i], b = ub[i], c = sh[i & 3], d = uh[i & 3], e = sw[i & 3];
    unsigned long g = uw[i & 3];
    long r = a * 3 + b;
    r = r * 7 + id(c) + d;      /* (across a call) */
    r = r * 11 + e + (long)g;
    volatile signed char vs = p[i];
    signed char loc[2] = { p[i], (signed char)k };
    r += vs + loc[(int)(k & 1)];
    int t = sw[i & 3];          /* (read twice: the load stays) */
    r += (long)t * t;
    return r;
}

int main(void)
{
    long h = 0;
    for (int i = 0; i < 8; i++)
        h = h * 131 + mix(sb, i, i * 3);
    printf("%ld\n", h);
    return 0;
}
