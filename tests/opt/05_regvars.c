/* OPTI_REGVARS (locals in callee-saved registers) in the cases that break
   it: addresses taken (&x, in a nested block, in a statement expression,
   after many uses, in sizeof, of a parameter), setjmp/longjmp with
   modified locals, more live locals than registers, recursion and calls
   between uses (callee-saved values survive), alloca and VLAs, varargs,
   struct returns, loops rotated and not, signed and unsigned char and
   short (widths and extension), pointer arithmetic on register pointers,
   shadowing, goto into blocks, switch, a cast as an lvalue ((char)x = 0),
   static locals, the same name declared twice on one line, compound
   literals, cleanups. The expected output is gcc's (-O0). Inline asm:
   06_regvars_asm.c. */
#include <stdio.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>
#include <stdlib.h>
#ifdef __PECC__
#define alloca __builtin_alloca
#else
#include <alloca.h>
#endif

static unsigned long hash = 5381;
static void mix(unsigned long v) { hash = hash * 33 + v; }

static void bump(int *p) { *p += 7; }
static int ident(int x) { return x; }

/* the address taken after many uses: x must stay in memory, and the
   callee's write must be seen */
static int addr_late(int n)
{
    int x = 0, i;
    for (i = 0; i < n; i++)
        x += i * 3;
    x += x * 2 + x;
    bump(&x);
    return x;
}

/* taken in a nested block and a statement expression */
static int addr_nested(int n)
{
    int a = n, b = n * 2, c = 0, i;
    for (i = 0; i < n; i++) {
        c += a + b;
        if (i == 3) {
            int *p = &a;
            *p += 100;
        }
    }
    c += ({ int *q = &b; *q += 1; *q; });
    return a + b + c;
}

/* &x[0] on a pointer: the address of what it points to, x itself may live
   in a register; a parameter whose address is taken */
static int addr_param(int *arr, int n, int k)
{
    int *p = &arr[0], s = 0, i;
    for (i = 0; i < n; i++)
        s += p[i];
    bump(&k);
    return s + k;
}

/* in sizeof only: the address is never used, but taken in pass 1 */
static int addr_sizeof(int n)
{
    int x = n, i, s = 0;
    for (i = 0; i < n; i++)
        s += x + (int)sizeof(&x);
    return s;
}

static jmp_buf jb;
static void jump(int v) { longjmp(jb, v); }

/* modified after setjmp, read after longjmp (gcc -O0 keeps them in memory;
   pecc gives a function that calls setjmp no register variables) */
static int with_setjmp(int n)
{
    int a = 1, b = 2, i, r;
    for (i = 0; i < n; i++)
        a += i, b *= 2;
    r = setjmp(jb);
    if (r)
        return a * 1000 + b + r;
    a = 77;
    b = 88;
    jump(5);
    return 0;
}

/* more live locals than callee-saved registers, across calls */
static long many(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        a += b; b += c; c += d; d += e; e += f; f += g; g += h; h += a;
        a ^= ident((int)h);
        mix(a + b + c + d + e + f + g + h);
    }
    return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13 + g * 17 + h * 19;
}

static int fib(int n)
{
    int a, b;
    if (n < 2)
        return n;
    a = fib(n - 1);
    b = fib(n - 2);
    return a + b;
}

/* recursion with values live across the recursive calls */
static long walk(int depth, long acc)
{
    long here = acc * 3 + depth, i, s = 0;
    if (depth == 0)
        return acc;
    for (i = 0; i < depth; i++)
        s += here ^ i;
    return walk(depth - 1, s + here) + here + s;
}

static int with_alloca(int n)
{
    int i, s = 0;
    unsigned char *p = alloca(n);
    for (i = 0; i < n; i++)
        p[i] = (unsigned char)(i * 7);
    {
        int v[n], j;
        for (j = 0; j < n; j++)
            v[j] = p[j] + j;
        for (j = 0; j < n; j++)
            s += v[j];
    }
    for (i = 0; i < n; i++)
        s += p[i];
    return s;
}

static long vsum(int n, ...)
{
    va_list ap;
    long s = 0;
    int i;
    va_start(ap, n);
    for (i = 0; i < n; i++)
        s = s * 3 + va_arg(ap, int);
    va_end(ap);
    return s;
}

struct big { long a, b, c, d; };
static struct big mkbig(int n)
{
    struct big r;
    long k = n, i;
    for (i = 0; i < 4; i++)
        k = k * 5 + i;
    r.a = k, r.b = k + 1, r.c = k * 2, r.d = n;
    return r;
}

static int loops(int n)
{
    int i = 0, j, s = 0;
    while (i < n) {
        for (j = 0; j < i; j++) {
            if (j == 5)
                continue;
            if (j > 20)
                break;
            s += j * i;
        }
        i++;
    }
    do
        s -= i;
    while (--i > n / 2);
    for (;;) {
        if (++i > n)
            break;
        s ^= i;
    }
    return s;
}

static int widths(int n)
{
    signed char sc = 0;
    unsigned char uc = 0;
    short ss = 0;
    unsigned short us = 0;
    int i, s = 0;
    _Bool b = 0;
    for (i = 0; i < n; i++) {
        sc += 37;
        uc += 91;
        ss += 12345;
        us += 54321;
        b = !b;
        s += sc + uc + ss + us + b;
    }
    s += (sc < 0) + (uc > 200) * 2 + (ss < 0) * 4 + (us > 40000) * 8;
    return s;
}

static long ptrs(long *a, int n)
{
    long *p = a, *e = a + n, s = 0;
    char *c = (char *)a;
    while (p < e) {
        s += *p++;
        s += *(p - 1) / 2;
    }
    p = e - 1;
    while (p >= a)
        s ^= *p--;
    s += e - a;
    s += c[8];
    return s;
}

static int shadow(int n)
{
    int x = n, s = 0;
    {
        int x = n * 2;
        s += x;
        {
            int x = n * 3, i;
            for (i = 0; i < 3; i++)
                s += x++;
        }
        s += x;
    }
    s += x;
    return s;
}

static int gotos(int n)
{
    int s = 0, i = 0;
    if (n > 2)
        goto inside;
    s = 1000;
    {
        int t;
    inside:
        t = n * 5;
        for (i = 0; i < n; i++)
            s += t + i;
    }
    if (s < 10000 && n-- > 0)
        goto inside;
    return s;
}

static int sw(int n)
{
    int s = 0, i;
    for (i = 0; i < n; i++) {
        switch (i % 5) {
        case 0: s += 1;
        case 1: s += 10; break;
        case 2: { int k = i * 3; s += k; } break;
        case 3: s -= i; break;
        default: s ^= i;
        }
    }
    return s;
}

/* a cast as an lvalue (pecc): it stores the byte only */
static int castlv(int n)
{
    int x = 0x12345678, k;
#ifdef __PECC__
    for (k = 0; k < n; k++)
        (char)x = (char)k;
#else
    for (k = 0; k < n; k++)
        *(char *)&x = (char)k;
#endif
    return x;
}

static int statics(int n)
{
    static int calls;
    static const int tab[] = { 3, 1, 4, 1, 5, 9, 2, 6 };
    int i, s = 0;
    calls++;
    for (i = 0; i < n; i++)
        s += tab[i % (sizeof tab / sizeof tab[0])];
    return s * 10 + calls;
}

#define SQ(v) ({ int _t = (v); _t * _t; })
/* the same name declared twice on one line (a macro): left in memory */
static int twice_line(int n)
{
    int i, s = 0;
    for (i = 0; i < n; i++)
        s += SQ(i) + SQ(i + 1);
    return s;
}

static int literals(int n)
{
    int i, s = 0;
    for (i = 0; i < n; i++) {
        int *p = (int[]){ i, i * 2, i * 3 };
        s += p[0] + p[1] + p[2] + (int){ 5 };
    }
    return s;
}

static int cleaned;
static void done(int *p) { cleaned += *p; }
static int cleanup(int n)
{
    int i, s = 0;
    for (i = 0; i < n; i++) {
        int c __attribute__((cleanup(done))) = i;
        s += c;
    }
    return s + cleaned;
}

/* parameters: many, some on the stack, char and short ones */
static long params(signed char c, short s, unsigned char uc, unsigned short us,
                   int i, long l, int a7, long a8)
{
    long r = 0;
    int k;
    for (k = 0; k < 4; k++)
        r += c + s * 2 + uc * 3 + us * 4 + i * 5 + l * 6 + a7 * 7 + a8 * 8 + k;
    return r;
}

/* a pointer parameter incremented, an unsigned counter wrapping */
static unsigned count(const char *p)
{
    unsigned n = 0;
    unsigned char u = 250;
    while (*p) {
        n += (unsigned char)*p++;
        u++;
    }
    return n * 1000 + u;
}

/* what preprocessing changes in a body besides its tokens: #pragma pack
   (both passes lay the structs out as -O0), an #include */
static int marks(int n)
{
    int s = 0, i;
#pragma pack(push, 1)
    struct P { char c; int i; };
#pragma pack(pop)
    struct Q { char c; int i; };
    for (i = 0; i < n; i++)
        s += (int)sizeof(struct P) * 100 + (int)sizeof(struct Q);
#include "05_regvars.h"
    return s;
}

int main(void)
{
    long arr[16];
    int ia[10], i;
    struct big b;

    for (i = 0; i < 16; i++)
        arr[i] = i * 1000003L - 50;
    for (i = 0; i < 10; i++)
        ia[i] = i * i - 7;
    printf("addr %d %d %d %d\n", addr_late(20), addr_nested(9), addr_param(ia, 10, 3), addr_sizeof(6));
    printf("setjmp %d\n", with_setjmp(5));
    {
        long m = many(30);
        printf("many %ld %lu\n", m, hash);
    }
    printf("fib %d walk %ld\n", fib(20), walk(6, 1));
    printf("alloca %d vsum %ld\n", with_alloca(37), vsum(6, 1, -2, 3, -4, 5, 6));
    b = mkbig(9);
    printf("big %ld %ld %ld %ld\n", b.a, b.b, b.c, b.d);
    printf("loops %d widths %d %d\n", loops(30), widths(1000), widths(7));
    printf("ptrs %ld shadow %d gotos %d %d sw %d\n", ptrs(arr, 16), shadow(4), gotos(5), gotos(1), sw(40));
    i = statics(20);
    printf("castlv %x statics %d %d\n", castlv(3), i, statics(3));
    printf("twice %d literals %d cleanup %d\n", twice_line(10), literals(10), cleanup(6));
    printf("params %ld count %u\n", params(-3, -300, 200, 60000, 77, -123456789L, 5, 9), count("hello, world"));
    printf("marks %d\n", marks(4));
    return 0;
}
