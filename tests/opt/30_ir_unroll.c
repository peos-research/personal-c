/* -fopt-ir: loops of a few constant rounds unrolled (ir_unroll): up and
   down, by 1 and by 3, 0, 1, 16 and 17 rounds (17: kept), an unsigned
   counter that wraps, the counter and reductions read after the loop, a
   local array indexed by the counter, a memset's array */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static long __attribute__((noinline)) up(const int *p)
{
    long s = 0;
    int k;
    for (k = 1; k < 3; k++)
        s = s * 10 + p[k];
    return s * 100 + k;
}

static long __attribute__((noinline)) down(const int *p)
{
    long s = 0;
    int k;
    for (k = 9; k > 0; k -= 3)
        s = s * 7 + p[k];
    return s + k;
}

static int __attribute__((noinline)) none(int x)
{
    for (int k = 5; k < 5; k++)
        x *= 3;
    return x;
}

static int __attribute__((noinline)) one(int x)
{
    for (int k = 0; k < 1; k++)
        x = x * 3 + k;
    return x;
}

static int __attribute__((noinline)) sixteen(int x)
{
    for (int k = 0; k < 16; k++)
        x = x * 31 + k;
    return x;
}

static int __attribute__((noinline)) seventeen(int x)
{
    for (int k = 0; k < 17; k++)
        x = x * 31 + k;
    return x;
}

static unsigned __attribute__((noinline)) wraps(unsigned x)
{
    unsigned k;
    for (k = 0xfffffffeu; k != 2; k++)
        x = x * 5 + k;
    return x + k;
}

static int64_t __attribute__((noinline)) mm(const int32_t xy[6])
{
    int64_t x[3] = { xy[0], xy[2], xy[4] }, y[3] = { xy[1], xy[3], xy[5] };
    int64_t lx = x[0], hx = x[0], ly = y[0], hy = y[0];
    for (int k = 1; k < 3; k++) {
        lx = x[k] < lx ? x[k] : lx;
        hx = x[k] > hx ? x[k] : hx;
        ly = y[k] < ly ? y[k] : ly;
        hy = y[k] > hy ? y[k] : hy;
    }
    return lx + hx * 3 + ly * 5 + hy * 7 + x[1] * y[2];
}

static int __attribute__((noinline)) zeroed(int n)
{
    int t[6];
    memset(t, 0, sizeof t);
    for (int k = 0; k < 4; k++)
        t[k] += n * k;
    return t[0] + t[1] * 2 + t[2] * 3 + t[3] * 4 + t[4] + t[5];
}

int main(void)
{
    int p[10] = { 3, 1, 4, 1, 5, 9, 2, 6, 5, 3 };
    int32_t a[6] = { 5, -3, 9, 12, -4, 7 };
    printf("%ld %ld %d %d %d %d %u %lld %d\n", up(p), down(p), none(7), one(7), sixteen(7),
           seventeen(7), wraps(3), (long long)mm(a), zeroed(5));
    return 0;
}
