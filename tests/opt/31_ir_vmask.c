/* -fopt-ir: a load in a branch's arm, inside the struct a load before it
   read (the front's object), runs before the branch (ir_spec_load); a
   count under conditions is one add (ir_select_add); the vectorizer takes
   comparisons as masks and members of an array of pairs (every other
   element) */
#include <stdio.h>
#include <stdint.h>

struct pt { int32_t x, y; };
struct q { int32_t a; uint32_t b; };

static uint64_t __attribute__((noinline)) inside(const struct pt *p, int n, int w)
{
    uint64_t c = 0;
    for (int i = 0; i < n; i++)
        if (p[i].x < w && p[i].y < w && p[i].x > -w)
            c++;
    return c;
}

static long __attribute__((noinline)) preds(const struct pt *p, long n, int w)
{
    long a = 0, b = 0, c = 0, d = 0;
    for (long i = 0; i < n; i++) {
        a += p[i].x >= w;
        b += p[i].y <= w;
        c += p[i].x == p[i].y;
        d += p[i].x != w;
    }
    return a + 3 * b + 7 * c + 11 * d;
}

static unsigned __attribute__((noinline)) mixed(const struct pt *p, int n, int w)
{
    unsigned s = 0;
    for (int i = 0; i < n; i++)
        s += (unsigned)(p[i].x > w) + (unsigned)p[i].y;
    return s;
}

static int __attribute__((noinline)) xored(const struct pt *p, int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s ^= (p[i].x < 0) ^ (p[i].y < 0);
    return s;
}

static uint64_t __attribute__((noinline)) second(const struct q *p, int n)
{
    uint64_t c = 0;
    for (int i = 0; i < n; i++)
        if (p[i].a > 5 && p[i].b == 7)
            c++;
    return c;
}

int main(void)
{
    static struct pt p[1003];
    static struct q q[77];
    uint32_t s = 12345;
    int i, n;
    for (i = 0; i < 1003; i++) {
        s = s * 1103515245 + 12345;
        p[i].x = (int32_t)(s >> 8) % 2001 - 1000;
        s = s * 1103515245 + 12345;
        p[i].y = (int32_t)(s >> 8) % 2001 - 1000;
        if (i % 13 == 0)
            p[i].y = p[i].x;
    }
    for (i = 0; i < 77; i++)
        q[i].a = i % 11, q[i].b = i % 9;
    for (n = 0; n <= 9; n++)
        printf("%llu ", (unsigned long long)inside(p, n, 500));
    printf("\n%llu %llu %llu\n", (unsigned long long)inside(p, 1003, 300),
           (unsigned long long)inside(p, 1003, -5), (unsigned long long)inside(p, 1000, 1001));
    printf("%ld %ld %ld\n", preds(p, 1003, 17), preds(p, 5, -400), preds(p, 0, 1));
    printf("%u %u %d %d\n", mixed(p, 1003, 0), mixed(p, 7, -1000), xored(p, 1003), xored(p, 6));
    printf("%llu\n", (unsigned long long)second(q, 77));
    return 0;
}
