/* -fopt-ir: a function indexing a local array keeps its scalars as values
   and its arrays in memory, also where the index's displacement lies
   outside the array (a[i - 10]), in small arrays (char[8], int[1]) and
   in a struct */
#include <stdio.h>

struct pair { int a, b; };

static int __attribute__((noinline)) pick(int n)
{
    return n * 3 % 7;
}

int main(void)
{
    int before = 5, a[16], after = 7, one[1], i, s = 0;
    char buf[8];
    struct pair pr[2];
    long t = 0;

    for (i = 0; i < 16; i++)
        a[i] = i * i;
    for (i = 10; i < 26; i++)
        s += a[i - 10] + before - after;
    one[0] = 41;
    for (i = 0; i < 8; i++)
        buf[i] = (char)('a' + i);
    i = pick(3);
    one[i - 2] += 1;
    buf[i % 8] = 'Z';
    pr[0].a = 1, pr[0].b = 2, pr[1].a = 3, pr[1].b = 4;
    pr[i % 2].b += 10;
    for (i = 0; i < 8; i++)
        t = t * 31 + buf[i];
    before += a[pick(4)];
    after -= a[15];
    printf("%d %d %d %ld %d %d %d %d\n", s, one[0], before + after, t, pr[0].b, pr[1].b,
           buf[2], a[5]);
    return 0;
}
