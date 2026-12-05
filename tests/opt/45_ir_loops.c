/* Loop counters (PECC-IR.md IR.6, -fopt-irloops): counters proven to stay
   in [0, 2^31 - 1] without a sign extension (steps of 1 and 2, < and <=,
   the test on the counter, its next value or a sum), their divisions and
   remainders by powers of two as shifts and masks; counters that may be
   negative, or wrap, keep their signed arithmetic; a pointer's steps */
#include <stdio.h>
#include <stdint.h>
#include <limits.h>

static int32_t arr[4096];

static long sum_steps(int n)
{
    long s = 0;
    int i, k;
    for (i = 0; i + 2 < 4096; i += 2)
        s += arr[i] - arr[i + 1] + arr[i + 2] / 4 + i % 8;
    for (k = 1; k <= 16; k++)
        s += arr[k * 3] + k / 2;
    for (i = 0; i < n; i++)
        s ^= (long)arr[i & 4095] * (i % 16) + i / 32;
    return s;
}

/* may be negative: the signed division and remainder stay */
static long negatives(int from)
{
    long s = 0;
    int i;
    for (i = from; i < from + 40; i++)
        s += i / 4 + i % 8 + (long)i;
    return s;
}

/* a counter near INT_MAX: no assumption it stays small */
static long near_max(int from)
{
    long s = 0;
    int i;
    for (i = from; i <= INT_MAX - 3; i += 3)
        s += (long)i % 1000 + i / 8;
    return s;
}

static uint32_t steps(const uint8_t *p, int n)
{
    uint32_t h = 0;
    while (n-- > 0) {
        h = h * 31 + p[0];
        p += 1;
        h ^= p[0];
        p += 1;
        h += p[0] << 3;
        p += 2;
    }
    return h;
}

/* constants through branches (IR.5, ir_sccp): mode is 3 on every way that runs */
static int sccp(int n, const int32_t *a)
{
    int mode = 3, s = 0, i;
    for (i = 0; i < n; i++) {
        int k = mode * 2;
        if (k == 6)
            s += a[i];
        else
            s -= a[i] * 7 + mode;
        if (mode != 3)
            mode = i;
    }
    return s;
}

/* a small value (zero-extended from 16 bits) by a negative constant: signed */
static __attribute__((noinline)) int negdiv(unsigned short u)
{
    return u % -112 + u / -7 * 3;
}

int main(void)
{
    uint8_t bytes[400];
    int i;
    for (i = 0; i < 4096; i++)
        arr[i] = (int32_t)(i * 2654435761u) >> 3;
    for (i = 0; i < 400; i++)
        bytes[i] = (uint8_t)(i * 37);
    printf("%ld %ld %ld\n", sum_steps(5000), negatives(-25), near_max(INT_MAX - 20));
    printf("%u %d\n", steps(bytes, 99), sccp(1000, arr));
    printf("%d %d\n", negdiv(39636), negdiv(5));
    return 0;
}
