/* musttail and calls by registers and memory with arguments that take no place: a struct without members, one of an
   unnamed bit-field alone (no class: neither a register nor memory of the callee's). Whether the first was in memory
   pecc took from a value never set. */
#include <stdio.h>
struct none { };
struct gap { int : 32; };
__attribute__((noinline)) static long last(long a, struct none n, long b, struct none m)
{
    return a * 100 + b;
}
__attribute__((noinline)) static long first(long a, struct none n, long b, struct none m)
{
    __attribute__((musttail)) return last(a + 1, n, b + 2, m);
}
__attribute__((noinline)) static long gaps(struct gap g, int a, struct none n, double x, struct gap h, long b)
{
    return a * 1000 + (long)x * 10 + b;
}
__attribute__((noinline)) static struct gap makes(int *p) { ++*p; return (struct gap){ }; }
int main(void)
{
    struct none n;
    struct gap g = { };
    int count = 0;
    printf("%ld\n", first(3, n, 4, n));
    printf("%ld\n", gaps(g, 5, n, 6.5, makes(&count), 7));
    printf("%d %d %d\n", count, (int)sizeof(struct none), (int)sizeof(struct gap));
    return 0;
}
