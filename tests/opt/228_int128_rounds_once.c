/* __int128 to floating types and back: rounded once, the same for a constant
   and at run time. A constant went through long double (rounded twice, a
   negative one three times); at run time a long double went through double,
   which lost its last 11 bits both ways. */
#include <stdio.h>

typedef unsigned __int128 u128;
typedef __int128 i128;

#define B(n) ((u128)1 << (n))
/* a tie of float's 24 bits, and a bit far below that breaks it upwards */
#define F1 (B(100) | B(76) | 1)
/* the same of double's 53 bits */
#define D1 (B(120) | B(67) | 1)
/* a tie of long double's 64 bits, odd above it: to even is up */
#define L1 (B(100) | B(37) | B(36))
#define L2 (L1 - 1) /* just below the tie: down */

static const float cf[] = { (float)F1, (float)-(i128)F1, (float)(F1 - 1), (float)(i128)-1, (float)~(u128)0 };
static const double cd[] = { (double)D1, (double)-(i128)D1, (double)(D1 - 1), (double)(i128)-1, (double)~(u128)0 };
static const long double cl[] = { (long double)L1, (long double)-(i128)L1, (long double)L2,
    (long double)-(i128)L2, (long double)(i128)0x7fffffffffffffff, (long double)(i128)-3 };

static volatile u128 zero;

static void put(const char *what, u128 v)
{
    printf("%s %016llx%016llx\n", what, (unsigned long long)(v >> 64), (unsigned long long)v);
}

int main(void)
{
    u128 z = zero, f = F1 ^ z, d = D1 ^ z, l = L1 ^ z, m = L2 ^ z;
    float rf[] = { (float)f, (float)-(i128)f, (float)(f - 1), (float)((i128)z - 1), (float)~z };
    double rd[] = { (double)d, (double)-(i128)d, (double)(d - 1), (double)((i128)z - 1), (double)~z };
    long double rl[] = { (long double)l, (long double)-(i128)l, (long double)m, (long double)-(i128)m,
        (long double)(i128)(z + 0x7fffffffffffffff), (long double)((i128)z - 3) };
    int i, bad = 0;

    for (i = 0; i < 5; i++)
        bad += (cf[i] != rf[i]) + (cd[i] != rd[i]);
    for (i = 0; i < 6; i++)
        bad += cl[i] != rl[i];
    printf("%d differ\n", bad);
    put("float", (u128)rf[0]);
    put("float", (u128)-rf[1]);
    put("float", (u128)rf[2]);
    put("double", (u128)rd[0]);
    put("double", (u128)-rd[1]);
    put("double", (u128)rd[2]);
    for (i = 0; i < 6; i++)
        put("long double", (u128)(i128)rl[i]);
    put("unsigned", (u128)rl[0]);
    put("constant", (u128)(i128)(long double)-(i128)L1);
    return 0;
}
