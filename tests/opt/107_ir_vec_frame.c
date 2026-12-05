/* Vector loops on arrays in the frame, in functions whose frame is packed
   again (xl_frame_compact). Such a loop reaches its array at rbp + a
   displacement its own program holds, no instruction: the frame's packing
   takes each as an indexed access and moves the displacement with the
   array (it once left every function with a vector loop unpacked). Each
   function has objects that go (out parameters of functions copied in,
   which become values) above its arrays, so the arrays move. A load
   summed; a store; loads and a store of three arrays; w[i - 2] under a
   64-bit counter, its constant in the displacement, from a constant start
   and from a start that may be negative (the arrays then move as one);
   w[i - 60] from 60, its displacement in the array below (the access is
   w's: where its first round is); an unsigned counter; bytes widened; two
   loops of one array; an array before and after the ones that go. The
   arrays are filled and read back by loops with a call in them, which
   stay as they are. The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

__attribute__((noinline)) static unsigned mix(unsigned x)
{
    x ^= x >> 15, x *= 0x2c1b3c6du, x ^= x >> 12, x *= 0x297a2d39u, x ^= x >> 15;
    return x;
}

static void two(int x, long *lo, long *hi) { *lo = x * 3L, *hi = x + 7L; }

/* objects above the arrays that go: twenty-four out parameters */
#define GONE(x) \
    long g0, g1, g2, g3, g4, g5, g6, g7, g8, g9, g10, g11, \
         g12, g13, g14, g15, g16, g17, g18, g19, g20, g21, g22, g23; \
    two((x) + 0, &g0, &g1), two((x) + 1, &g2, &g3), two((x) + 2, &g4, &g5), two((x) + 3, &g6, &g7), \
    two((x) + 4, &g8, &g9), two((x) + 5, &g10, &g11), two((x) + 6, &g12, &g13), two((x) + 7, &g14, &g15), \
    two((x) + 8, &g16, &g17), two((x) + 9, &g18, &g19), two((x) + 10, &g20, &g21), two((x) + 11, &g22, &g23)
#define GSUM (g0 + g1 + g2 + g3 + g4 + g5 + g6 + g7 + g8 + g9 + g10 + g11 \
              + g12 + g13 + g14 + g15 + g16 + g17 + g18 + g19 + g20 + g21 + g22 + g23)

__attribute__((noinline)) static long sum_load(int x, int n)
{
    GONE(x);
    int a[300], i;
    long s = 0;
    for (i = 0; i < 300; i++)
        a[i] = (int)mix((unsigned)(i + x));
    for (i = 0; i < n; i++)
        s += a[i];
    return s + GSUM;
}

__attribute__((noinline)) static unsigned long store(const unsigned *src, int x, int n)
{
    GONE(x);
    unsigned b[260];
    unsigned long s = 0;
    int i;
    for (i = 0; i < 260; i++)
        b[i] = 0x5a5a5a5au;
    for (i = 0; i < n; i++)
        b[i] = src[i] * 3u + (unsigned)x;
    for (i = 0; i < 260; i++)
        s = s * 31u + mix(b[i]);
    return s + (unsigned long)GSUM;
}

__attribute__((noinline)) static unsigned long three(int x, int n)
{
    GONE(x);
    unsigned a[200], b[200], c[200];
    unsigned long s = 0;
    int i;
    for (i = 0; i < 200; i++)
        a[i] = mix((unsigned)i + 1u), b[i] = mix((unsigned)(i * 7 + x)), c[i] = 0x11111111u;
    for (i = 0; i < n; i++)
        c[i] = (a[i] ^ b[i]) + (a[i] >> 3);
    for (i = 0; i < 200; i++)
        s = s * 131u + mix(c[i]);
    return s + (unsigned long)GSUM;
}

/* w[i - 2] and w[i]: the first's constant is in its displacement, below w */
__attribute__((noinline)) static long behind(int x, long from, long n)
{
    GONE(x);
    int below[64], w[280];
    long s = 0, i;
    for (i = 0; i < 64; i++)
        below[i] = (int)mix((unsigned)(i ^ x)) & 0xffff;
    for (i = 0; i < 280; i++)
        w[i] = (int)mix((unsigned)(i * 3 + x)) & 0xfffff;
    for (i = 2; i < n; i++)
        s += w[i - 2] + w[i];
    for (i = from; i < n; i++)
        s += w[i - 2] - (w[i] >> 1);
    for (i = 0; i < 64; i++)
        s += below[i] * (long)mix((unsigned)i);
    return s + GSUM;
}

/* w[i - 60] from i = 60: the displacement lies in b, below w and the objects
   that go; the access is w's, where the loop's first round reads */
__attribute__((noinline)) static long first(int x, long n)
{
    int w[280];
    GONE(x);
    int b[64];
    long s = GSUM, i;
    for (i = 0; i < 64; i++)
        b[i] = (int)mix((unsigned)(i ^ x)) & 0xffff;
    for (i = 0; i < 280; i++)
        w[i] = (int)mix((unsigned)(i * 3 + x)) & 0xfffff;
    for (i = 60; i < n; i++)
        s += w[i - 60];
    for (i = 0; i < 64; i++)
        s += b[i] * (long)mix((unsigned)i);
    return s;
}

__attribute__((noinline)) static unsigned long wide(int x, long lo, long n)
{
    GONE(x);
    uint64_t d[150];
    unsigned long s = 0;
    long i;
    for (i = 0; i < 150; i++)
        d[i] = (uint64_t)mix((unsigned)i) << 20 ^ mix((unsigned)x);
    for (i = lo; i < n; i++)
        s += d[i] ^ (d[i] << 3);
    return s + (unsigned long)GSUM;
}

__attribute__((noinline)) static unsigned uns(int x, unsigned n)
{
    GONE(x);
    unsigned e[150], t = 0;
    int k;
    for (k = 0; k < 150; k++)
        e[k] = mix((unsigned)(k + 99 + x));
    for (unsigned i = 0; i < n; i++)
        t ^= e[i] << 3;
    return t + (unsigned)GSUM;
}

__attribute__((noinline)) static unsigned long bytes(int x, int n)
{
    GONE(x);
    unsigned char buf[333];
    unsigned short h[170];
    unsigned long s = 0, t = 0;
    int i, m;
    for (i = 0; i < 333; i++)
        buf[i] = (unsigned char)mix((unsigned)(i + x));
    for (i = 0; i < 170; i++)
        h[i] = (unsigned short)mix((unsigned)(i * 5 + x));
    for (i = 0; i < n; i++)
        s += buf[i];
    m = n / 2;
    for (i = 0; i < m; i++)
        t += h[i];
    return s * 65537u + t + (unsigned long)GSUM;
}

/* an array above the ones that go and one below, two loops on the lower */
__attribute__((noinline)) static unsigned long around(int x, int n)
{
    unsigned hi[100];
    GONE(x);
    unsigned lo[220];
    unsigned long s = 0, t = 0;
    int i;
    for (i = 0; i < 100; i++)
        hi[i] = mix((unsigned)(i + 3 * x));
    for (i = 0; i < 220; i++)
        lo[i] = mix((unsigned)(i * 11 + x));
    for (i = 0; i < n; i++)
        s += lo[i] >> 4;
    for (i = 0; i < n; i++)
        lo[i] = lo[i] * 5u + (unsigned)i;
    for (i = 0; i < 100 && i < n; i++)
        t += hi[i] & 0xfffu;
    for (i = 0; i < 220; i++)
        t = t * 33u + mix(lo[i]);
    return s + t + (unsigned long)GSUM;
}

int main(void)
{
    static const int ns[] = { 0, 1, 3, 4, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 100, 199, 200 };
    unsigned src[260];
    int k, i;
    for (i = 0; i < 260; i++)
        src[i] = mix((unsigned)i * 2654435761u);
    for (k = 0; k < (int)(sizeof ns / sizeof ns[0]); k++) {
        int n = ns[k];
        printf("n %3d: sum_load %ld store %lu three %lu\n", n, sum_load(k, n), store(src, k, n), three(k, n));
        printf("       behind %ld %ld %ld\n", behind(k, 2, n), behind(k, 5, n + 40), behind(k, n > 2 ? n : 2, n + 9));
        printf("       wide %lu %lu bytes %lu around %lu\n",
               wide(k, 0, n < 150 ? n : 150), wide(k, n < 100 ? n : 100, 150),
               bytes(k, n), around(k, n));
        printf("       uns %u first %ld\n", uns(k, (unsigned)(n < 150 ? n : 150)), first(k, 60 + n));
    }
    return 0;
}
