/* -fcheck-undefined and -fcheck-overflow (PECC-RELIABILITY.md
   CR8): a shift's count is checked, and signed + - * of int and wider, each
   operand evaluated once; constant expressions, sizeof, dead code, unsigned
   types and pointers are left alone. Built without the switches it runs as
   any program. With them its output is the same, and each line with a
   comment "bad N: TEXT" stops it with that text when BAD is N
   (tools/pecctest/checks.c reads N, the text and the line here). */
#include <stdio.h>

typedef long long ll;
typedef unsigned long long ull;
#define IMAX 2147483647
#define IMIN (-IMAX - 1)
#define LMAX 9223372036854775807LL
#define LMIN (-LMAX - 1)

static int checks, calls;
static volatile int hidden;
static volatile ll hidden_ll;

static __attribute__((noinline)) int hide(int x) { hidden = x; return hidden; }
static __attribute__((noinline)) ll hidel(ll x) { hidden_ll = x; return hidden_ll; }
static int next(int x) { calls++; return x; }

#define IS(e, v) (checks++, (e) != (v) ? (void)printf("line %d: %s is not %s\n", __LINE__, #e, #v) : (void)0)

/* contexts that have to stay constant, whatever the values */
enum { SHIFTED = 1 << 31 >> 31, SUM = IMAX - 1 + 1 };
static int table[1 << 3] = { [2 + 1] = 1 << 30, [7 - 1] = -(3 * 4) };
static int size_of = sizeof(IMAX + 1) + sizeof(1 << 40);
static long at = (long)&((char *)8)[1 << 2] + 1;
_Static_assert((1LL << 40) / 1024 == 1 << 30, "a constant expression");
#if (1 << 4) + 1 != 17
#error "#if"
#endif

struct bits { unsigned five : 5; signed two : 2; unsigned six : 6; int wide : 31; ll ten : 10; ull long40 : 40; };

/* a leaf function: its variables in the registers a call may write */
static __attribute__((noinline)) int leaf(int a, int b, int c, int d, int e, int f)
{
    int s = 0, i;
    for (i = a; i < b; i++)
        s = s * c + (i << d) - (e >> f) + i * a - b;
    return s;
}
static inline int twice(int x) { return x * 2; }
static inline int up(int x, int n) { return (x + 1) << n; }

#ifndef NO_FLOATS                       /* (-mgeneral-regs-only) */
static __attribute__((noinline)) ll mixed(int a, ll b, double d, float f, int n)
{
    /* values of every kind held while the checks are made */
    return (ll)(d * 2.0 + (a + n) * f) + (b - ((ll)a << n)) * (a - n) + (a > n) + (b >> (n & 63));
}
static __attribute__((noinline)) long double extended(long double x, int a, int b)
{
    return x + (a * b + (a << b));
}
#endif

static void good(void)
{
    int i, n = hide(31), one = hide(1), a[8] = { 0 }, *p = a + 4;
    unsigned u = 1;
    ll l;
    struct bits b = { .five = 31, .two = -1, .six = 63, .wide = 1073741823, .ten = -512, .long40 = 1ull << 39 };
    volatile int v = 5;
    signed char c;
    short s;
    unsigned short us;

    /* shifts up to the width */
    IS(one << n, IMIN);
    IS(hide(-8) >> n, -1);
    IS(1u << n, 0x80000000u);
    IS(hidel(1) << hide(63), LMIN);
    IS((char)one << n, IMIN);
    IS(one << b.five, IMIN);
    IS(1ull << b.six, 1ull << 63);
    IS(one << (n > 3), 2);
    IS(one << hidel(4), 16);
    IS(b.long40 >> hide(39), 1);
    IS((int)((__int128)one << hide(100) >> hide(99)), 2);
    {
        _BitInt(17) q = 1;
        unsigned _BitInt(40) r = 1;
        IS((int)(q << hide(15)), 32768);
        IS((ull)(r << hide(39)), 1ull << 39);
        IS((int)(q + (_BitInt(17))hide(65535)), -65536);        /* not checked */
    }
    i = 1, i <<= hide(30), IS(i, 1 << 30);
    i >>= next(29), IS(i, 2);
    u <<= n, IS(u, 1u << 31);
    c = 1, c <<= hide(7), IS(c, -128);                          /* converted back */
    s = -1, s >>= hide(20), IS(s, -1);

    /* signed + - * up to the ends */
    IS(hide(IMAX - 1) + one, IMAX);
    IS(hide(IMAX - 1) + 1, IMAX);
    IS(hide(IMIN + 5) - 5, IMIN);
    IS(hide(IMIN + 5) + -5, IMIN);
    IS(-1 - hide(IMAX), IMIN);
    IS(-1 - hide(IMIN), IMAX);
    IS(0 - hide(IMAX), -IMAX);
    IS(-hide(IMAX), -IMAX);
    IS(hide(-65536) * hide(32768), IMIN);
    IS(hide(46340) * hide(46340), 2147395600);
    IS(hide(-1073741824) * 2, IMIN);
    IS(hide(715827882) * 3, 2147483646);
    IS(hide(-715827882) * 3, -2147483646);
    IS(hide(1073741824) * -2, IMIN);
    IS(hide(IMAX) * -1, -IMAX);
    IS(hide(IMIN) * one, IMIN);
    IS(hide(IMIN) * 0, 0);
    IS(hidel(LMAX - 1) + hidel(1), LMAX);
    IS(hidel(LMIN + 1) + hidel(-1), LMIN);
    IS(hidel(LMAX) + hidel(LMIN), -1);
    IS(hidel(LMIN) - hidel(LMIN), 0);
    IS(hidel(-1) - hidel(LMIN), LMAX);
    IS(hidel(LMAX) - one, LMAX - 1);
    IS(hidel(-4294967296) * hidel(2147483648), LMIN);
    IS(hidel(3037000499) * hidel(3037000499), 9223372030926249001);
    IS(hidel(LMIN) * hidel(1), LMIN);
    IS(hidel(LMAX) * hidel(-1), -LMAX);
    IS(hidel(-922337203685477580) * 10, -9223372036854775800);
    IS(-hidel(LMAX), -LMAX);
    IS(IMAX - 1 + 1, IMAX);
    IS(b.wide + 1, 1073741824);
    IS(b.wide + b.wide + 1, IMAX);
    IS(b.ten - 1, -513);
    b.ten += 1000, IS(b.ten, 488);
    b.two++, IS(b.two, 0);
    b.ten *= 3, IS(b.ten, 440);                                 /* 1464, its low 10 bits */

    /* converted back to a narrower type: no overflow */
    c = 127, c++, IS(c, -128);
    c--, IS(c, 127);
    s = 32767, s += 1, IS(s, -32768);
    us = 65535, ++us, IS(us, 0);
    c = -128, c = -c, IS(c, -128);
    i = IMAX - 1, IS(i++, IMAX - 1), IS(i, IMAX), IS(--i, IMAX - 1);
    i = IMIN + 1, IS(i--, IMIN + 1), IS(++i, IMIN + 1);
    l = LMAX - 1, IS(++l, LMAX), IS(l--, LMAX), IS(l, LMAX - 1);

    /* unsigned types wrap */
    u = 0, u--, IS(u, 4294967295u);
    IS(u + one, 0u);
    IS(u * u, 1u);
    IS(-u, 1u);
    IS(hidel(-1) * 2ull, -2ull);

    /* pointers */
    IS(&p[hide(-4)] - a, 0);
    IS(p + one - 5, a);
    p++, --p, IS(p - a, 4);
    for (i = 0; i < 7; i++)
        a[i + 1] = i, a[i] += a[i + 1] - i;
    IS(a[hide(6) + 1], 6);
    {
        /* what the vectorizer takes without the switches */
        static int to[40], from[40];
        int k, sum = 0;
        for (k = 0; k < 40; k++)
            from[k] = k - 20;
        for (k = 0; k < 40; k++)
            to[k] = from[k] * 3 + 7;
        for (k = 0; k < 40; k++)
            sum += to[k] << 1;
        IS(sum, 440);
    }

    /* each operand once, in its place */
    calls = 0;
    i = next(3) + next(4) * next(5) - (next(1) << next(2));
    i += next(6), i <<= next(1), a[next(2)] *= next(7), a[next(3)] -= next(1);
    IS(i, 50);
    IS(calls, 11);
    v += 1, v <<= 1, v++, IS(v, 13);
    IS(v + v * v, 182);

    IS(leaf(1, 6, 3, 2, 100, 3), -1283);
    IS(twice(hide(21)) + up(hide(2), 3), 66);
#ifndef NO_FLOATS
    IS(mixed(7, 1000, 2.5, 0.5f, 3), 3912);
    IS(extended(0.5L, 5, 3) == 55.5L, 1);
#endif

    /* not evaluated */
    IS(sizeof(hide(IMAX) + 1), 4);
    IS(1 ? 7 : 1 << 40, 7);
    IS(0 && IMAX + 1, 0);
    if (0)
        i = one << 32, i = -IMIN;
    IS(__builtin_constant_p(3 + 4), 1);
    switch (one) {
    case (1 << 2) - 3:
        checks++;
    }
    IS(SHIFTED, -1);
    IS(SUM, IMAX);
    IS(table[3] + table[6], 1073741812);
    IS(size_of, 8);
    IS(at, 13);
}

static __attribute__((noinline)) int add_all(const int *q, int n)
{
    int s = 0;
    while (n--)
        s += *q++;                      /* bad 30: signed overflow (2000000000 + 1000000000, 32 bits) */
    return s;
}
static inline int less(int x, int y) { return (x - y) < 0; }    /* bad 31: signed overflow (-2147483648 - 1, 32 bits) */

static ll bad(int which)
{
    int one = hide(1), i = hide(IMAX), m = hide(IMIN), a[4] = { 0, 1000000000, 1000000000, 1000000000 }, *p = a;
    ll l = hidel(LMAX), g = hidel(4294967296), r = 0;
    unsigned u = one;
    unsigned short us = hide(65535);
    char c = one;
    struct bits b = { .five = one, .two = -1, .wide = 5 };

    if (which == 1)
        r = one << hide(32);            /* bad 1: shift count out of range (32, width 32) */
    if (which == 2)
        r = one >> hide(-1);            /* bad 2: shift count out of range (-1, width 32) */
    if (which == 3)
        r = l << hide(64);              /* bad 3: shift count out of range (64, width 64) */
    if (which == 4)
        one <<= hide(33);               /* bad 4: shift count out of range (33, width 32) */
    if (which == 5)
        l >>= hide(100);                /* bad 5: shift count out of range (100, width 64) */
    if (which == 6)
        r = c << hide(32);              /* bad 6: shift count out of range (32, width 32) */
    if (which == 7)
        r = one << 40;                  /* bad 7: shift count out of range (40, width 32) */
    if (which == 8)
        r = 1 << 32;                    /* bad 8: shift count out of range (32, width 32) */
    if (which == 9)
        r = u >> hide(32);              /* bad 9: shift count out of range (32, width 32) */
    if (which == 10)
        r = one << b.two;               /* bad 10: shift count out of range (-1, width 32) */
    if (which == 11)
        r = (int)((_BitInt(17))one << hide(17));    /* bad 11: shift count out of range (17, width 17) */
    if (which == 12)
        r = (ll)((__int128)one << hide(128));       /* bad 12: shift count out of range (128, width 128) */
    if (which == 13)
        r = one << g;                   /* bad 13: shift count out of range (4294967296, width 32) */
    if (which == 14)
        r = i + one;                    /* bad 14: signed overflow (2147483647 + 1, 32 bits) */
    if (which == 15)
        r = m - one;                    /* bad 15: signed overflow (-2147483648 - 1, 32 bits) */
    if (which == 16)
        r = i * hide(-2);               /* bad 16: signed overflow (2147483647 * -2, 32 bits) */
    if (which == 17)
        r = -m;                         /* bad 17: signed overflow (-(-2147483648), 32 bits) */
    if (which == 18)
        i++;                            /* bad 18: signed overflow (2147483647 + 1, 32 bits) */
    if (which == 19)
        r = --m;                        /* bad 19: signed overflow (-2147483648 - 1, 32 bits) */
    if (which == 20)
        i += 2;                         /* bad 20: signed overflow (2147483647 + 2, 32 bits) */
    if (which == 21)
        a[2] *= 3;                      /* bad 21: signed overflow (1000000000 * 3, 32 bits) */
    if (which == 22)
        r = 10 - m;                     /* bad 22: signed overflow (10 - -2147483648, 32 bits) */
    if (which == 23)
        r = l + one;                    /* bad 23: signed overflow (9223372036854775807 + 1, 64 bits) */
    if (which == 24)
        r = -2 - l;                     /* bad 24: signed overflow (-2 - 9223372036854775807, 64 bits) */
    if (which == 25)
        r = g * g;                      /* bad 25: signed overflow (4294967296 * 4294967296, 64 bits) */
    if (which == 26)
        l *= 10;                        /* bad 26: signed overflow (9223372036854775807 * 10, 64 bits) */
    if (which == 27)
        r = us * us;                    /* bad 27: signed overflow (65535 * 65535, 32 bits) */
    if (which == 28)
        r = &p[i + 1] != p;             /* bad 28: signed overflow (2147483647 + 1, 32 bits) */
    if (which == 29)
        r = IMAX + 1;                   /* bad 29: signed overflow (2147483647 + 1, 32 bits) */
    if (which == 30)
        r = add_all(a, 4);
    if (which == 31)
        r = less(m, one);
    if (which == 32)
        r = m * -1;                     /* bad 32: signed overflow (-2147483648 * -1, 32 bits) */
    if (which == 33)
        r = hidel(LMIN) - hidel(1);     /* bad 33: signed overflow (-9223372036854775808 - 1, 64 bits) */
    if (which == 34)
        r = -hidel(LMIN);               /* bad 34: signed overflow (-(-9223372036854775808), 64 bits) */
    if (which == 35)
        r = one ? i * 2 : 0;            /* bad 35: signed overflow (2147483647 * 2, 32 bits) */
    if (which == 36)
        r = 1 + (i
            - b.two);                   /* bad 36: signed overflow (2147483647 - -1, 32 bits) */
    return r ^ one ^ i ^ l ^ m ^ a[2];
}

int main(void)
{
#ifdef BAD
    hidden_ll = bad(hide(BAD));
    printf("went on\n");
#else
    volatile int no = 0;
    if (no)
        hidden_ll = bad(no);
#endif
    good();
    printf("%d checks\n", checks);
    return 0;
}
