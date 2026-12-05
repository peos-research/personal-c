/* OPTI_INLINE (-fopt-inline): calls of static functions whose body is one
   return of an expression, expanded where they are called (pecc,
   TO.4, track inline). The
   output is gcc's; pecc's argument order (left to right, which C leaves
   unspecified) is checked by code.sh against pecc -O0 */
#include <stdio.h>

typedef unsigned long long u64;
typedef unsigned int u32;
typedef unsigned char u8;

static int cnt;
static int side(int v) { cnt++; return v; } /* (two statements: called) */

/* the crypto helpers' shape */
static u64 rotr64(u64 x, u64 n) { return (x >> n) ^ (x << (64 - n)); }
static u32 rotl32(u32 x, u32 n) { return (x << n) ^ (x >> (32 - n)); }
static inline u32 ror(u32 x, int n) { return x >> n | x << (32 - n); }
static inline u32 get_be32(const u8 *p)
{
    return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}
static u64 load64_le(const u8 s[8])
{
    return (u64)s[0] | ((u64)s[1] << 8) | ((u64)s[2] << 16) | ((u64)s[3] << 24)
        | ((u64)s[4] << 32) | ((u64)s[5] << 40) | ((u64)s[6] << 48) | ((u64)s[7] << 56);
}

static int add(int a, int b) { return a + b; }
static int sub(int a, int b) { return a - b; }
static int none(void) { return 42; }
static int unused(int a, int b) { return 7; }       /* parameters used 0 times */
static int twice(int a) { return a * a + a; }       /* many times */
static int once(int a) { return -a; }

/* conversions to the return type */
static signed char tochar(int x) { return x; }
static u8 touchar(int x) { return x; }
static short toshort(long x) { return x; }
static unsigned touns(int x) { return x; }
static int toint(long long x) { return x; }
static _Bool tobool(int x) { return x; }
static _Bool ptrbool(const void *p) { return p; }
static int trunc_(double d) { return d; }
static double todouble(int x) { return x; }
static float mulf(float a, float b) { return a * b; }
static double half(double d) { return d / 2; }
static char *adv(char *p, int n) { return p + n; }
static const void *voidp(const int *p) { return p + 1; }
static long long mul64(int a, int b) { return (long long)a * b; }
static int lt(int a, int b) { return a < b; }
static unsigned neu(int a, int b) { return a != b; } /* a comparison, unsigned */
static long long gl = 5;
static long long cmpu(signed char p) { return (long long)((p ? (gl && neu(p, 3)) : p) - p); }

/* parameter types */
static int sx(signed char c) { return c; }
static unsigned us(unsigned short s) { return s * 2u; }
static int b2(_Bool b) { return b + 1; }
static int at(const int *p, int i) { return p[i]; }
static int rd(volatile int *p) { return *p + *p; }
static u64 addk(u64 x, u64 k) { return x + k; }
static u32 add32(u32 x, u32 k) { return x + k; }
static int sh(int x, int n) { return x << n >> n; }
typedef int (*binop)(int, int);
static int ap(binop f, int a, int b) { return f(a, b); }

/* parameters stored to: never constants */
static int incn(int n) { return ++n; }
static int cm(int a, int b) { return a++, a + b; }
static int asg(int a, int b) { return a = b * 2, a + 1; }

/* the address of a parameter: not expanded */
static int deref(int x) { return *&x + 1; }
static int szaddr(int x) { return (int)sizeof(&x); }

/* variadic: not expanded */
static int va(int n, ...) { return n * 3; }

/* recursion: not expanded (directly), or once (through another) */
static int fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }
static int even(int n);
static int odd(int n) { return n == 0 ? 0 : even(n - 1); }
static int even(int n) { return n == 0 ? 1 : odd(n - 1); }

/* deeper than the limit */
static int d6(int x) { return x + 6; }
static int d5(int x) { return d6(x) + 5; }
static int d4(int x) { return d5(x) + 4; }
static int d3(int x) { return d4(x) + 3; }
static int d2(int x) { return d3(x) + 2; }
static int d1(int x) { return d2(x) + 1; }

/* names the caller may declare again */
int K = 5;
static int useK(int a) { return a + K; }
enum { K3 = 3 };
static int k3(int x) { return x * K3; }
typedef int T;
static T dbl(T a) { return (T)a * 2; }
struct pt { int x, y; };
static int px(struct pt *p) { return p->x + p->y; }
static int szpt(void) { return (int)sizeof(struct pt); }
int y = 10;
static int py(int x) { return x + y; }
static int gg;
static int plusg(int a) { return a + gg; }

/* builtins */
static int likely1(int x) { return __builtin_expect(x > 0, 1) ? 1 : 2; }

/* called before it is defined: not expanded */
static int later(int x);
static int uselater(int a) { return later(a) + 1; }
static int later(int x) { return x * 3; }

/* in a loop, with -fopt-loops replayed from tokens */
static int lim(int n) { return n * 2; }

/* regvars: many calls in a loop over locals */
static u64 mix(u64 a, u64 b, int r)
{
    int i;
    for (i = 0; i < r; i++) {
        a += b;
        b = rotr64(b ^ a, 32);
        a += b;
        b = rotr64(b ^ a, 24);
        a = rotr64(a, 16) + rotl32((u32)b, 7);
        b ^= rotr64(a, 63);
    }
    return a ^ b;
}

static int (*tab[])(int, int) = { add, sub };
static int st_sz = sizeof(add(1, 2));

int main(void)
{
    u8 buf[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    int arr[4] = { 10, 20, 30, 40 }, i, s;
    char text[] = "abcdef";
    struct pt p = { 3, 4 };
    volatile int vol = 21;
    struct { int b : 3; unsigned u : 4; } bf = { -3, 9 };

    /* the crypto shapes */
    printf("%016llx %016llx %016llx\n", rotr64(0x0123456789abcdefULL, 32),
           rotr64(0x0123456789abcdefULL, 1), rotr64(0x8000000000000001ULL, 63));
    printf("%08x %08x %08x\n", rotl32(0x80000001u, 1), ror(0x12345678u, 8), ror(1, 31));
    printf("%08x %016llx\n", get_be32(buf), load64_le(buf));
    printf("%016llx\n", mix(1, 2, 50));

    /* once, and arguments with side effects */
    cnt = 0;
    s = add(side(3), side(4));
    printf("add %d cnt %d\n", s, cnt);
    i = 5;
    s = add(i++, 10);
    printf("i %d s %d\n", i, s);
    s = twice(i++);
    printf("i %d twice %d\n", i, s);
    cnt = 0;
    s = unused(side(1), side(2));
    printf("unused %d cnt %d\n", s, cnt);
    printf("none %d once %d\n", none(), once(-9));

    /* conversions */
    printf("%d %d %d %u %d\n", tochar(300), touchar(-1), toshort(70000L), touns(-2), toint(0x100000005LL));
    printf("%d %d %d %d\n", tobool(256), tobool(0), ptrbool(arr), ptrbool(0));
    printf("%d %d %.2f %.2f %.3f\n", trunc_(3.99), trunc_(-2.5), todouble(7), mulf(1.5f, 2.0f), half(5));
    printf("%c %d\n", *adv(text, 2), (int)((const int *)voidp(arr) - arr));
    *adv(text, 0) = 'Z';
    printf("%s %lld %d %d\n", text, mul64(100000, 300000), lt(1, 2) + lt(2, 1), lt(-1, 0) ? 5 : 6);
    printf("%d %d\n", add(tochar(200), 1), touchar(200) + 1);
    printf("sizeof %d %d %d\n", (int)sizeof(tochar(1)), (int)sizeof(touchar(1) + 0), (int)sizeof(mul64(1, 2)));

    /* parameter types */
    printf("%d %u %d %d %d\n", sx(200), us(-1), b2(5), b2(0), at(arr, 2));
    printf("%d %d %d %d\n", rd(&vol), add(bf.b, 1), add(bf.u, 1), b2(0.5));
    printf("%016llx %08x %08x %d\n", addk(1, 0x123456789abcULL), add32(1, 0xffffffffu), add32(5, -1), sh(5, 4));
    printf("%d %d %d %d\n", ap(add, 2, 3), ap(sub, 2, 3), tab[0](4, 5), tab[1](4, 5));

    /* constants: used 0, 1, many times; stored to */
    printf("%d %d %d %d %d\n", incn(5), cm(1, 2), asg(7, 3), twice(6), unused(1, 2));

    /* address of a parameter, variadic, through pointers */
    printf("%d %d %d\n", deref(4), szaddr(1), va(2, 3, 4));
    {
        int (*fp)(int, int) = add;
        printf("%d %d %d\n", fp(1, 2), (*add)(3, 4), (&sub)(9, 4));
    }

    /* recursion, depth */
    printf("%d %d %d %d\n", fact(5), even(10), odd(7), d1(0));

    /* nested in arguments */
    printf("%016llx %d %d\n", rotr64(rotr64(0xfedcba9876543210ULL, 8), 16),
           add(add(1, 2), add(3, add(4, 5))), twice(twice(2)));

    /* names declared again by the caller */
    printf("%d %d %d %d %d\n", useK(1), k3(2), dbl(4), px(&p), szpt());
    {
        int K = 100, K3 = 50, T = 3;
        printf("%d %d %d %d\n", useK(1), k3(2), dbl(T), K + K3);
    }
    {
        struct pt { char c; } q = { 1 };
        int y = 1;
        printf("%d %d %d\n", szpt(), (int)sizeof q, py(y));
    }
    {
        int x = 7;
        printf("%d %d\n", py(x), plusg(gg = 5));
    }

    /* short circuits, conditions, builtins; a comparison's result of
       another type as the last operand of && */
    printf("%lld %lld %lld\n", cmpu(-125), cmpu(3), cmpu(0));
    cnt = 0;
    s = 0 && add(side(1), 2);
    s += 1 || add(side(1), 2);
    printf("%d cnt %d %d %d\n", s, cnt, likely1(3), likely1(-3));
    s = lt(1, 2) ? add(1, 1) : sub(1, 1);
    printf("%d\n", s);

    /* loops: condition and increment are calls */
    for (s = 0, i = 0; i < lim(5); i = add(i, 1))
        s += twice(i);
    printf("loop %d %d\n", s, i);
    i = 0;
    while (lt(i, add(3, 4)))
        i = add(i, 2);
    printf("while %d\n", i);
    i = 0;
    do
        i = add(i, 3);
    while (lt(i, 10));
    printf("do %d\n", i);

    /* statement expressions, initializers, sizeof */
    s = ({ int t = add(1, 2); t * add(t, 1); });
    printf("stmt %d\n", s);
    {
        int a = add(1, 2), b[3] = { add(1, 1), sub(9, 2), 3 };
        struct pt c = { add(2, 3), sub(2, 3) };
        static int st = sizeof(sub(1, 2));
        printf("init %d %d %d %d %d %d %d %d\n", a, b[0], b[1], b[2], c.x, c.y, st, st_sz);
    }
    cnt = 0;
    s = sizeof(add(side(1), 2)) + sizeof(none());
    printf("sizeof %d cnt %d\n", s, cnt);
    switch (add(1, 2)) {
    case sizeof(add(1, 2)) - 1:
        printf("case 3\n");
        break;
    default:
        printf("default\n");
    }

    /* before the definition */
    printf("later %d %d\n", uselater(4), later(5));
    return 0;
}
