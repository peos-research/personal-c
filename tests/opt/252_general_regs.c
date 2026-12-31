/* Without vector registers (-mgeneral-regs-only: gen.c's owns): more values than registers go round, so that one in a
 * register and one in the frame change places with nothing to keep either in. */
#include <stdio.h>
typedef unsigned u32; typedef unsigned long long u64;
#define N __attribute__((noinline))
N static u64 around(int n, u64 a, u64 b)
{
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j, o = k + l, q = m ^ o, r = q + a, s = r ^ b;
    for (int z = 0; z < n; z++) {
        u64 t = a;
        a = b, b = c, c = d, d = e, e = f, f = g, g = h, h = i, i = j, j = k, k = l, l = m, m = o, o = q, q = r, r = s, s = t + z;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25 ^ o * 27 ^ q * 29 ^ r * 31 ^ s * 33;
}
N static u64 swapped(int n, u64 a, u64 b)
{
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j, o = k + l, q = m ^ o, r = q + a, s = r ^ b;
#define SWAP(x, y) do { u64 t = x; x = y; y = t; } while (0)
    for (int z = 0; z < n; z++) {
        SWAP(a, s); SWAP(b, r); SWAP(c, q); SWAP(d, o); SWAP(e, m); SWAP(f, l); SWAP(g, k); SWAP(h, j);
        if (z & 1)
            i += z;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25 ^ o * 27 ^ q * 29 ^ r * 31 ^ s * 33;
}
N static u64 six(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13; }
N static u64 turned(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, int n) { for (int i = 0; i < n; i++) { u64 t = a; a = b, b = c, c = d, d = e, e = f, f = t; } return six(f, e, d, c, b, a); }
int main(void)
{
    for (int i = 0; i < 9; i++)
        printf("%llx %llx %llx\n", around(i, 3, 5), swapped(i, 3, 5), turned(1, 2, 3, 4, 5, 6, i));
    return 0;
}
