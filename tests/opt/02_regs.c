/* OPTI_REGS (rsi, rdi, r8-r10 for expressions) and its peepholes, in the
   cases that break them: many values live at once, calls inside
   expressions (the argument registers are expression registers too),
   arguments in every register and on the stack, variadic calls, struct
   arguments and returns in registers and in memory, function pointers,
   bytes in %sil/%dil (stores, comparisons, sign extension), conversions to
   and from floating point with values in r8-r10, struct copies while rsi
   and rdi hold values, zero and comparisons with zero, jumps to the next
   instruction. The expected output is gcc's. */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>

typedef struct { long a, b; } two;          /* two registers */
typedef struct { char c[3]; } three;         /* one register */
typedef struct { long a, b, c; } big;        /* memory */
typedef struct { int x; double d; } mixed;   /* an integer and an SSE register */

static int seven(int a, int b, int c, int d, int e, int f, int g)
{
    return a * 1 + b * 3 + c * 5 + d * 7 + e * 11 + f * 13 + g * 17;
}

static long nine(long a, long b, long c, long d, long e, long f, long g, long h, long i)
{
    return a - b + c - d + e - f + g - h + i * 2;
}

static two mktwo(long a, long b) { two t; t.a = a; t.b = b; return t; }
static big mkbig(long a) { big g; g.a = a; g.b = a * 2; g.c = a * 3; return g; }
static three mkthree(char a) { three t; t.c[0] = a; t.c[1] = a + 1; t.c[2] = a + 2; return t; }
static long sumtwo(two t, long k, two u) { return t.a * k + t.b - u.a + u.b; }
static long sumbig(big g, int k) { return g.a + g.b * k + g.c; }
static int sumthree(int k, three t, int m) { return k + t.c[0] + t.c[1] * 2 + t.c[2] * 3 + m; }
static double summixed(mixed m, int k) { return m.x + m.d * k; }

static int vsum(int n, ...)
{
    va_list ap;
    int s = 0, i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        s = s * 3 + va_arg(ap, int);
    va_end(ap);
    return s;
}

static long vmix(const char *fmt, ...)
{
    va_list ap;
    long s = 0;
    va_start(ap, fmt);
    for (; *fmt; fmt++) {
        if (*fmt == 'l')
            s = s * 5 + va_arg(ap, long);
        else if (*fmt == 'c')
            s = s * 7 + (char)va_arg(ap, int);
        else if (*fmt == 't') {
            two t = va_arg(ap, two);
            s = s * 11 + t.a - t.b;
        } else if (*fmt == 'b') {
            big g = va_arg(ap, big);
            s = s * 13 + g.a + g.c;
        }
    }
    va_end(ap);
    return s;
}

/* many values live at once, more than eight registers */
static long pressure(long a, long b, long c, long d, long e, long f)
{
    long x = ((a + b) * (c - d) ^ (e | f)) + ((a * c) - (b * d)) * ((e + f) - (a - c))
        + (((a ^ b) & (c | d)) * 4) - ((e * e) % 7 + (f * f) / 3)
        + ((a + 1) * (b + 2) * (c + 3) * (d + 4) * (e + 5) * (f + 6))
        - (((a - f) * (b - e)) + ((c - d) * (d - c)) + ((e - b) * (f - a)));
    return x + seven(a, b, c, d, e, f, a + b) * (seven(f, e, d, c, b, a, 1) - nine(a, b, c, d, e, f, a, b, c));
}

/* calls in the middle of every argument */
static int nested(int k)
{
    return seven(seven(k, 1, 2, 3, 4, 5, 6), k + seven(1, k, 1, k, 1, k, 1), seven(2, 2, 2, 2, 2, 2, k) * k,
                 k - 1, seven(k, k, k, k, k, k, k) % 1000, k * 8, vsum(4, k, k + 1, seven(1, 1, 1, 1, 1, 1, k), k * k));
}

static unsigned char bytes[16];
static signed char sbytes[16];

/* byte values, comparisons and stores while many registers hold values */
static unsigned byteregs(int a, int b, int c, int d, int e, int f)
{
    int i;
    unsigned n = 0;
    for (i = 0; i < 16; i++) {
        bytes[i] = (unsigned char)(a * i + b) + (unsigned char)(c * i) - (unsigned char)(d + e * f);
        sbytes[i] = (signed char)(a - i * 37) + (signed char)(e * i) - (signed char)f;
        n += (bytes[i] > sbytes[i]) + (sbytes[i] < 0) * 2 + ((a < b) == (c < d)) * 4
            + ((signed char)(a * 91) < (signed char)(b * 77)) * 8 + ((e != f) ^ (a == i)) * 16;
    }
    for (i = 0; i < 16; i++)
        n = n * 3 + bytes[i] - sbytes[i];
    return n;
}

/* comparison results (setcc, movzbl) in every register at once */
static unsigned cmps(int a, int b, int c, int d, int e, int f)
{
    signed char sc[9];
    unsigned n = (a < b) + ((c < d) * 2 + ((e < f) * 4 + ((a < c) * 8 + ((b < d) * 16 + ((c < e) * 32
            + ((d < f) * 64 + ((a == f) * 128 + ((b != e) * 256 + ((c >= a) * 512)))))))));
    int i;
    for (i = 0; i < 9; i++)
        sc[i] = (signed char)((a * i) ^ (b + i)) + (signed char)(c - i) * (signed char)(d * i + e) - (signed char)(f * (1 << i));
    for (i = 0; i < 9; i++)
        n = n * 5 + sc[i] + (sc[i] < sc[(i + 1) % 9]) + (unsigned char)sc[i];
    return n;
}

static _Bool flags[8];

static int bools(int a, int b, int c, int d, int e, int f)
{
    int i, n = 0;
    for (i = 0; i < 8; i++) {
        flags[i] = (a * i > b) + (c < d * i) + (e == f) * i;
        n += flags[i] * (i + 1) + ((a + i) * (b - i) > (c + d * e)) + !(f - i);
    }
    return n;
}

/* conversions with values in r8-r10 */
static double conv(int a, unsigned b, long c, unsigned long d, int e, int f)
{
    double x = (double)(a * e) + (double)(b + (unsigned)f) / 3 + (float)(c - e) + (double)(long)(d / 7);
    int y = (int)(x / 1e3) + (int)(float)(a - f);
    long z = (long)(x * 1000) + (long)(double)(c * f);
    unsigned long w = (unsigned long)(x * x) + (unsigned long)(float)(d >> 20);
    return x + y + z + (double)w + (long double)(a * b * e) / 2;
}

/* struct copies in the middle of expressions (rep movs: rsi, rdi, rcx) */
static big gbig;

static long copies(long a, long b, long c, long d, long e)
{
    big x = mkbig(a), y, z[3];
    long s = a + b * c + d * e;
    y = x;
    z[0] = z[2] = mkbig(e);
    z[1] = y;
    z[(s & 1) + 1] = gbig = z[1];
    return s + z[2].a * b + z[1].c * c + gbig.b * d + (y.a - e);
}

static int (*fp[3])(int, int, int, int, int, int, int) = { seven, seven, seven };

int main(void)
{
    two t = mktwo(3, 4), u;
    big g = mkbig(5);
    three th = mkthree(7);
    mixed m = { 3, 1.5 };
    int i, z = 0, zz = 0;
    long l = 0;

    printf("seven %d nine %ld\n", seven(1, 2, 3, 4, 5, 6, 7), nine(1, 2, 3, 4, 5, 6, 7, 8, 9));
    printf("pressure %ld %ld\n", pressure(1, 2, 3, 4, 5, 6), pressure(-7, 11, -13, 17, -19, 23));
    printf("nested %d %d\n", nested(1), nested(-3));
    printf("structs %ld %ld %d %g\n", sumtwo(t, 5, mktwo(9, 10)), sumbig(g, 3), sumthree(1, th, 2), summixed(m, 4));
    u = mktwo(sumtwo(mktwo(1, 2), 3, mktwo(4, 5)), sumbig(mkbig(6), sumthree(2, mkthree(3), 4)));
    printf("structs2 %ld %ld\n", u.a, u.b);
    printf("vsum %d %d\n", vsum(3, 1, 2, 3), vsum(9, 1, 2, 3, 4, 5, 6, 7, 8, seven(1, 1, 1, 1, 1, 1, 1)));
    printf("vmix %ld\n", vmix("lctbl", 7L, 'x', mktwo(8, 9), mkbig(10), 11L));
    printf("bytes %u %u\n", byteregs(3, 5, 7, 11, 13, 17), byteregs(-29, 31, -37, 41, -43, 47));
    printf("bools %d %d\n", bools(1, 2, 3, 4, 5, 6), bools(-6, 5, -4, 3, -2, 1));
    printf("cmps %u %u\n", cmps(1, 2, 3, 4, 5, 6), cmps(6, -5, 4, -3, 2, -1));
    printf("conv %.6f %.6f\n", conv(1, 2, 3, 4, 5, 6), conv(-100, 3000000000u, -5000000000L, 0x76543210ul, 7, -9));
    gbig = mkbig(-2);
    printf("copies %ld %ld\n", copies(1, 2, 3, 4, 5), copies(2, -3, 4, -5, 6));
    for (i = 0; i < 3; i++)
        l += fp[i](i, i + 1, i + 2, fp[(i + 1) % 3](1, 2, 3, 4, 5, 6, i), i + 4, i + 5, i + 6);
    printf("pointers %ld\n", l);
    /* zero and comparisons with zero */
    for (i = -2; i < 3; i++) {
        z += (i == 0) + (i != 0) * 2 + (i < 0) * 4 + (i > 0) * 8 + (i <= 0) * 16 + (i >= 0) * 32;
        zz += ((unsigned)i == 0) + ((unsigned)i > 0) * 2 + ((long)i < 0) * 4 + ((unsigned long)i >= 0) * 8;
        if (i)
            z ^= 1;
        if (!i)
            zz ^= 64;
    }
    z = z ? z : 0;
    zz = !zz ? 0 : zz;
    printf("zero %d %d\n", z, zz);
    /* jumps that end up at the next instruction */
    for (i = 0; i < 4; i++) {
        if (i & 1) {
            z++;
        } else {
        }
        switch (i) {
        case 0: zz += 3; break;
        case 2: zz += 5; break;
        }
        z = i > 1 ? z + 1 : z;
    }
    printf("jumps %d %d\n", z, zz);
    return 0;
}
