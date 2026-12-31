/* The value stack (512 entries at first) grows while a value is split in two
   (__int128's halves): a call of 520 arguments, the last 40 such values.
   And an array of a struct in a register, its index a bit-field, a _Bool, an
   __int128. */
#include <stdarg.h>
#include <stdio.h>

typedef unsigned __int128 wide;

struct s { long e; short a[4]; unsigned k : 2; };
static __attribute__((noinline)) int pick(struct s *p, long i)
{
    int r = 0;
    for (int n = 0; n < 3; n++)
        r += p->a[p->k] * 3 + p->a[(_Bool)i] * 5 + p->a[(wide)i & 3], p->k++, i--;
    return r;
}

static __attribute__((noinline)) long sum(int n, ...)
{
    va_list ap;
    long r = 0;
    va_start(ap, n);
    for (int i = 1; i <= n; i++)
        r += va_arg(ap, int) * (long)i;
    va_end(ap);
    return r;
}

#define N10(n) n, n + 1, n + 2, n + 3, n + 4, n + 5, n + 6, n + 7, n + 8, n + 9
#define N80(n) N10(n), N10(n + 10), N10(n + 20), N10(n + 30), N10(n + 40), N10(n + 50), N10(n + 60), N10(n + 70)
#define A1(n) (int)(((q ^ p) + (n)) >> 1)
#define A10(n) A1(n), A1(n + 1), A1(n + 2), A1(n + 3), A1(n + 4), A1(n + 5), A1(n + 6), A1(n + 7), A1(n + 8), A1(n + 9)

int main(void)
{
    volatile int seven = 7;
    wide q = (wide)seven, p = q + 4;
    long want = 0;
    for (int i = 0; i < 520; i++)
        want += (long)(i < 480 ? i : ((7 ^ 11) + i) >> 1) * (i + 1);
    long r = sum(520, N80(0), N80(80), N80(160), N80(240), N80(320), N80(400), A10(480), A10(490), A10(500), A10(510));
    printf("%d %ld\n", r == want, r);
    struct s s = { 0, { 1, 20, 300, 4000 }, 1 };
    printf("%d\n", pick(&s, 2));
    return 0;
}
