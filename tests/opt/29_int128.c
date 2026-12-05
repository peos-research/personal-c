/* __int128 (x86_64): arithmetic, division, shifts, comparisons, conversions,
   arguments on the stack, struct members, static initializers, mode(TI),
   __uint128_t, against gcc's results */
#include <stdio.h>
#include <stdint.h>

typedef unsigned __int128 u128;
static unsigned int tdbl __attribute__((mode(TI)));
static __uint128_t __attribute__((noinline)) wide(uint64_t a, uint64_t b) { return (__uint128_t)a * b; }
typedef __int128 s128;

#define PR(n, x) printf("%s %016llx%016llx\n", n, (unsigned long long)((u128)(x) >> 64), (unsigned long long)(x))

struct S { char c; s128 v; int k; };
static struct S gs = { 1, -77, 3 };
static u128 tab[4] = { 1, (u128)1 << 64, ~(u128)0, 0x123456789ull };
static const s128 kmin = -((s128)1 << 126) * 2;

static s128 __attribute__((noinline)) div_(s128 a, s128 b) { return a / b; }
static s128 __attribute__((noinline)) mod_(s128 a, s128 b) { return a % b; }
static u128 __attribute__((noinline)) udiv_(u128 a, u128 b) { return a / b; }
static u128 __attribute__((noinline)) umod_(u128 a, u128 b) { return a % b; }
static u128 __attribute__((noinline)) shl_(u128 a, int c) { return a << c; }
static s128 __attribute__((noinline)) sar_(s128 a, int c) { return a >> c; }
static u128 __attribute__((noinline)) shr_(u128 a, int c) { return a >> c; }
static u128 __attribute__((noinline)) many(u128 a, int x, u128 b, long y, u128 c)
{
    return a * 3 + b * x + c * y;
}

static u128 __attribute__((noinline)) fact(int n)
{
    u128 r = 1;
    for (int i = 2; i <= n; i++)
        r *= i;
    return r;
}

int main(void)
{
    s128 vals[] = { 0, 1, -1, 7, -7, 1000000007, -((s128)1 << 100), ((s128)1 << 100) + 12345,
                    (s128)0x7fffffffffffffffll * 0x7fffffffffffffffll, kmin + 1 };
    int n = sizeof vals / sizeof vals[0];
    unsigned long long h = 0;
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            s128 a = vals[i], b = vals[j];
            if (b != 0 && !(a == kmin + 1 - 1 && b == -1)) {
                s128 q = div_(a, b), r = mod_(a, b);
                u128 uq = udiv_((u128)a, (u128)b), ur = umod_((u128)a, (u128)b);
                h = h * 31 + (unsigned long long)q + (unsigned long long)(q >> 64);
                h = h * 31 + (unsigned long long)r + (unsigned long long)(r >> 64);
                h = h * 31 + (unsigned long long)uq + (unsigned long long)(uq >> 64);
                h = h * 31 + (unsigned long long)ur + (unsigned long long)(ur >> 64);
            }
            h = h * 31 + (a < b) * 4 + (a <= b) * 2 + ((u128)a > (u128)b);
        }
    printf("h %llx %d %d\n", h, (int)sizeof tdbl, __SIZEOF_INT128__);
    PR("wide", wide(0xfffffffffffffffbull, 0xfffffffffffffff9ull));
    for (int c = 0; c < 128; c += 7) {
        PR("shl", shl_(tab[3] * 0x9e3779b97f4a7c15ull, c));
        PR("sar", sar_(vals[6], c));
        PR("shr", shr_(tab[2], c));
    }
    PR("many", many(tab[1], 5, tab[2], -9, tab[3]));
    PR("fact30", fact(30));
    PR("gs", gs.v);
    printf("%d %d\n", gs.c, gs.k);
    PR("kmin", kmin);
    {
        s128 x = 5;
        x++;
        ++x;
        x -= 100;
        x *= -3;
        x <<= 70;
        x >>= 3;
        x |= 1;
        x ^= tab[3];
        PR("x", x);
        u128 y = tab[2];
        y++;
        PR("y", y);
        y--;
        PR("y2", y);
    }
    {
        double d = 1e30, e = -12345678901234567890.0;
        float f = 3.5e20f;
        s128 a = (s128)d, b = (s128)e;
        u128 c = (u128)f;
        PR("d2i", a);
        PR("e2i", b);
        PR("f2u", c);
        printf("%.17g %.17g %.9g\n", (double)a, (double)vals[8], (float)tab[2]);
        printf("%.17g %.17g\n", (double)(u128)tab[2], (double)(s128)-3);
    }
    {
        int t = 0;
        u128 z = tab[1];
        if (z)
            t |= 1;
        if (!tab[0] || tab[0] == 1)
            t |= 2;
        while (z > 1)
            z >>= 1, t += 4;
        printf("t %d %d\n", t, (int)(tab[2] == ~(u128)0));
    }
    return 0;
}
