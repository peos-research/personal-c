/* Calls of preserve_none functions with more computed arguments than there are registers for expressions:
   one is saved to the frame while another is stored, which pecc did into the same place without -fopt-regs. */
#include <stdio.h>
#define FREE __attribute__((preserve_none, noinline))
typedef unsigned long u;
static int calls;
FREE static u eleven(u n, u a, u b, u c, u d, u e, u f, u g, u h, u i, u j)
{
    if (calls++ > 30) return n;
    if (n & 7) __attribute__((musttail)) return eleven(n - 1, b, a + 1, c, d, e ^ a, f, g, h, i, j);
    return n + a * 10 + b * 100 + c * 1000 + d * 10000 + e * 100000 + f * 1000000 + g * 10000000 + h * 100000000 + i * 1000000000 + j * 10000000000;
}
__attribute__((noinline)) static u computed(u a, u b)
{
    return eleven(a * 8, a + b, a ^ b, a - b, a | b, a & b, a + 1, b + 1, a * 3, b * 3, a + 2 * b)
           + eleven(a * 8 + 1, b, a, a ^ 7, b, a, b, a, b ^ 1, a, b);
}
int main(void)
{
    printf("%lu %lu\n", eleven(3, 2, 3, 4, 5, 6, 7, 8, 9, 1, 2), computed(1, 2));
    calls = 0;
    printf("%lu\n", computed(9, 5));
    return 0;
}
