/* Computed gotos whose target is in the frame, in a table at a constant index, a constant that is no label or never
 * set (both on a way never gone). */
#include <stdio.h>
#include <stdint.h>
typedef uint64_t u64; typedef uint32_t u32; typedef uint8_t u8; typedef uint16_t u16;
#define N __attribute__((noinline))
static u64 shown;
N static void thing(u64 x) { shown = shown * 3 + x; }
N static u64 place3(u64 a, u64 b)
{
    static const void *const at[] = { &&a1, &&b1, &&c1 };
    const void *next = at[1];
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j, n = 0;
#define TURN(x, y, z) a += b ^ x, b += c, c ^= d + y, d += e, e ^= f, f += g ^ z, g ^= h, h += i, i ^= j, j += k, k ^= l, l += m, m ^= a
a1: TURN(k, l, m);
    goto *next;
c1: a += 77;
    goto *next;
b1: thing(a); TURN(a, d, e);
    if (++n < 5) goto a1;
    if (n < 6) goto c1;
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25;
}
N static u64 place4(u64 a, u64 b)
{
    static const void *const at[] = { &&a1, &&b1, &&c1 };
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j, n = 0;
a1: TURN(k, l, m);
    goto *at[1];
c1: a += 77;
    goto *at[1];
b1: thing(a); TURN(a, d, e);
    if (++n < 5) goto a1;
    if (n < 6) goto c1;
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25;
}
/* a place that no label has, on a way never gone */
N static int place5(int x, int never)
{
    static const void *const at[] = { &&a1, &&b1 };
    if (never)
        goto *(const void *)8;
    if (x > 100)
        return at[0] != at[1];
a1: x += 3;
    if (x & 1)
        return x * 5;
b1: return x + 7;
}
N static int place6(int x, int never)
{
    static const void *const at[] = { &&a1, &&b1 };
    const void *p;
    if (never)
        goto *p;
    if (x > 100)
        return at[0] != at[1];
a1: x += 3;
    if (x & 1)
        return x * 5;
b1: return x + 7;
}
int main(void)
{
    for (u64 i = 0; i < 5; i++)
        printf("%llx %llx\n", (unsigned long long)place3(i, i * 77), (unsigned long long)place4(i, i * 5));
    for (int i = 0; i < 120; i += 9)
        printf("%d %d\n", place5(i, 0), place6(i, 0));
    printf("%llx\n", (unsigned long long)shown);
    return 0;
}
