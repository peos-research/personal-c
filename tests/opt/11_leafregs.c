/* OPTI_LEAFREGS: in a function that calls nothing, register variables in
   the caller-saved registers rdi, rsi, r8, r9 and r10 too, beside rbx and
   r12-r15, so up to ten locals in registers and three expression
   registers left (rax, rcx, rdx). Each function below calls nothing
   (a leaf), unless it says so; main() and check() print. The cases: more
   than ten candidates, the six parameter registers (rdx and rcx stay
   pecc's), division and modulo (rax, rdx), shifts by a variable (cl),
   expressions deeper than three registers, char and short variables in
   rsi and rdi (%sil, %dil), struct copies and struct returns (rep movs:
   no leaf), varargs with and without va_start, inline asm clobbering or
   asking for rsi, rdi, r8 (by name: S, D), alloca and VLAs, long double
   and its helpers, unsigned long long <-> double (helpers: calls),
   bitfields, setjmp, pointers to locals, a call only in dead code,
   recursion, compound literals, an aligned local, cleanups, switch,
   computed goto, statement expressions, atomics (calls). The expected
   output is gcc's (-O0). */
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <stdatomic.h>

typedef unsigned long u64;
typedef unsigned int u32;

static unsigned long hash = 5381;
static void mix(unsigned long v) { hash = hash * 33 + v; }

/* sixteen live words, Argon2's / BLAKE2b's round shape */
static void g16(u64 *v, int rounds)
{
    u64 a0 = v[0], a1 = v[1], a2 = v[2], a3 = v[3], a4 = v[4], a5 = v[5];
    u64 a6 = v[6], a7 = v[7], a8 = v[8], a9 = v[9], a10 = v[10];
    u64 a11 = v[11], a12 = v[12], a13 = v[13], a14 = v[14], a15 = v[15];
    int i;
    for (i = 0; i < rounds; i++) {
        a0 += a4 + 2 * (u32)a0 * (u32)a4; a12 ^= a0; a12 = (a12 >> 32) | (a12 << 32);
        a8 += a12; a4 ^= a8; a4 = (a4 >> 24) | (a4 << 40);
        a1 += a5; a13 ^= a1; a13 = (a13 >> 32) | (a13 << 32);
        a9 += a13; a5 ^= a9; a5 = (a5 >> 24) | (a5 << 40);
        a2 += a6; a14 ^= a2; a14 = (a14 >> 16) | (a14 << 48);
        a10 += a14; a6 ^= a10; a6 = (a6 >> 63) | (a6 << 1);
        a3 += a7; a15 ^= a3; a15 = (a15 >> 16) | (a15 << 48);
        a11 += a15; a7 ^= a11; a7 = (a7 >> 63) | (a7 << 1);
        a0 += a5; a15 ^= a0; a10 += a15; a5 ^= a10;
        a1 += a6; a12 ^= a1; a11 += a12; a6 ^= a11;
        a2 += a7; a13 ^= a2; a8 += a13; a7 ^= a8;
        a3 += a4; a14 ^= a3; a9 += a14; a4 ^= a9;
    }
    v[0] = a0; v[1] = a1; v[2] = a2; v[3] = a3; v[4] = a4; v[5] = a5;
    v[6] = a6; v[7] = a7; v[8] = a8; v[9] = a9; v[10] = a10; v[11] = a11;
    v[12] = a12; v[13] = a13; v[14] = a14; v[15] = a15;
}

/* SHA-256's eight words, 32-bit */
static u32 sha8(const u32 *w, int n)
{
    u32 a = 0x6a09e667, b = 0xbb67ae85, c = 0x3c6ef372, d = 0xa54ff53a;
    u32 e = 0x510e527f, f = 0x9b05688c, g = 0x1f83d9ab, h = 0x5be0cd19;
    u32 t1, t2;
    int i;
    for (i = 0; i < n; i++) {
        t1 = h + ((e >> 6 | e << 26) ^ (e >> 11 | e << 21) ^ (e >> 25 | e << 7))
            + ((e & f) ^ (~e & g)) + w[i & 15];
        t2 = ((a >> 2 | a << 30) ^ (a >> 13 | a << 19) ^ (a >> 22 | a << 10))
            + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h;
}

/* all six parameter registers, each used much; rdx and rcx stay pecc's */
static u64 params6(u64 p1, u64 p2, u64 p3, u64 p4, u64 p5, u64 p6)
{
    u64 s = 0, i;
    for (i = 0; i < 7; i++) {
        s += p1 * i + p2;
        s ^= p3 + p4 * 4;
        s -= p5 * p6 + i;
        p1 += 3; p2 ^= s; p3 -= 1; p4 += p1; p5 ^= p2; p6 += 1;
    }
    return s + p1 + p2 + p3 + p4 + p5 + p6;
}

/* parameters of every width, the narrow ones loaded and extended */
static long params_mixed(signed char c, unsigned short us, int i, unsigned u,
                         short sh, unsigned char uc)
{
    long s = 0;
    int k;
    for (k = 0; k < 5; k++) {
        s += c * 3 + us + (long)i * k + u + sh + uc;
        c += 100; us -= 7000; i ^= 0x7fffffff; u += 0x9e3779b9u; sh += 20000; uc += 99;
    }
    return s + c + us + i + u + sh + uc;
}

/* char and short locals in rsi or rdi (%sil, %dil) */
static int narrow(int n)
{
    signed char a = 1, b = -2, c = 3, d = -4, e = 5, f = -6, g = 7;
    unsigned char ua = 200, ub = 250;
    short sa = -300, sb = 400;
    int i;
    for (i = 0; i < n; i++) {
        a += b; b ^= c; c -= d; d += e; e ^= f; f += g; g -= a;
        ua += 17; ub += ua; sa -= ub; sb ^= sa;
    }
    return a + b + c + d + e + f + g + ua + ub + sa + sb;
}

/* division and modulo while every register variable is live: rax and rdx */
static long divmod(long x, long y, unsigned long ux, unsigned uy)
{
    long a = x, b = y | 1, c = 7, d = 11, e = 13, f = 17, g = 19, h = 23, i;
    unsigned long ua = ux;
    unsigned ub = uy | 1;
    for (i = 0; i < 9; i++) {
        a = a / b + a % c;
        c = (d * e) % (f + 1) + 2;
        d = d / ((g & 3) + 1) + h;
        e ^= (e + i) % 7;
        ua = ua / ub + ua % (ub + 3);
        ub = (ub * 7 + 1) % 1000 + 1;
        f += ua % 5; g -= (long)(ub / 3); h += f / (c | 1);
        b = (b * 3 + 1) | 1;
        x += a % 3 - (int)ub % 4;
        y -= (unsigned)ux / ub;
    }
    return a + b + c + d + e + f + g + h + (long)ua + ub + x + y;
}

/* 32-bit division and modulo, signed and unsigned */
static int divmod32(int x, int y)
{
    int a = x, b = y | 1, c = 3, d = 5, e = 7, f = 9, g = 11, h = 13, i;
    unsigned ua = (unsigned)x, ub = (unsigned)y | 1;
    for (i = 0; i < 8; i++) {
        a = a / b - a % (c + 1);
        c = (d + e) % 7 + 1; d = d * 3 % 1000 + f; e = e / (g % 3 + 1) + h;
        f ^= a % 5; g += b / 3; h -= c % 2;
        ua = ua / ub + ua % (ub + 2); ub = ub * 5 % 977 + 1;
        b = b * 3 | 1;
    }
    return a + b + c + d + e + f + g + h + (int)ua + (int)ub;
}

/* shifts by a variable: cl */
static u64 shifts(u64 x, u32 y, int n)
{
    u64 a = x, b = ~x, c = x * 3, d = 1, e = 2, f = 3, g = 4, h = 5;
    u32 s = y, t = y ^ 0x55;
    int i, k;
    long sa = -1000;
    for (i = 0; i < n; i++) {
        k = (int)(a & 63);
        a = (a << k) | (a >> (63 - k) >> 1);
        b ^= b >> (k & 31); c += c << (k & 7);
        d = d << 1 | (d >> 63); e += e >> (i + 1); f ^= f << (i & 15);
        g += (g >> (k & 15)) ^ h; h ^= h << (k & 3);
        s = (s << (k & 31)) | (s >> ((32 - (k & 31)) & 31));
        t ^= t >> (i & 7);
        sa >>= (k & 3); sa -= 977;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ s ^ t ^ (u64)sa;
}

/* expressions that need more than three registers, with ten register
   variables: the rest spilled */
static u64 deep(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f)
{
    u64 g = a + 1, h = b + 2, i = c + 3, j = d + 4, k;
    u64 s = 0;
    for (k = 0; k < 4; k++) {
        s += ((a + b) * (c - d)) ^ ((e + f) * (g - h)) ^ ((i + j) * (a - f))
            ^ (((a * b + c * d) * (e * f + g * h)) - ((i * j + a * c) * (b * d + e * g)));
        s += (a + (b + (c + (d + (e + (f + (g + (h + (i + (j + s))))))))));
        s ^= (a * 2 + b * 4) * (c * 8 + d * 16) / (((e & 7) + 1) * ((f & 3) + 1))
            % (((g | 1) * (h | 1)) | 1);
        a++; b += a; c ^= b; d -= c; e += d; f ^= e; g += f; h -= g; i ^= h; j += i;
    }
    return s + a + b + c + d + e + f + g + h + i + j;
}

/* deep pointer expressions: base + index registers */
static u64 deep_index(u64 *p, u64 *q, int n)
{
    u64 a = 0, b = 1, c = 2, d = 3, e = 4, f = 5, g = 6, h = 7;
    long i;
    for (i = 0; i < n; i++) {
        a += p[i] * q[n - 1 - i] + p[(i + 1) % n] * q[(i + 2) % n];
        b ^= p[i] + q[i] + p[n - 1 - i] + q[(i * 3) % n];
        c += (p[i] - q[i]) * (p[(i + 3) % n] - q[(i + 4) % n]) * (d + e);
        d += a; e ^= b; f += c; g ^= d; h += e;
        p[i] = a ^ b ^ c; q[i] = d + e + f + g + h;
    }
    return a + b + c + d + e + f + g + h;
}

/* a struct copy (rep movs, rsi, rdi, rcx): no leaf */
struct big { long v[9]; };
static long copies(struct big *out, const struct big *in, int n)
{
    struct big t;
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        t = *in;
        t.v[i % 9] += a;
        *out = t;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h + out->v[0];
}

/* struct returns: in registers (a leaf) and through memory (a copy) */
struct two { long a, b; };
static struct two ret_two(long x, long y)
{
    struct two r;
    long a = x, b = y, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < 5; i++) {
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    r.a = a + c + e + g;
    r.b = b + d + f + h;
    return r;
}
static struct big ret_big(long x)
{
    struct big r;
    long a = x, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < 5; i++) {
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    for (i = 0; i < 9; i++)
        r.v[i] = a + b * i + c * i * i + d + e + f + g + h;
    return r;
}

/* varargs: va_start copies the va_list (no leaf); one without va_ is */
static long va_sum(int n, ...)
{
    va_list ap;
    long s = 0, a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, i;
    va_start(ap, n);
    for (i = 0; i < n; i++) {
        s += va_arg(ap, long) * a;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= s;
    }
    va_end(ap);
    return s + a + b + c + d + e + f;
}
static long va_none(int n, ...)
{
    long a = n, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h;
}

#if defined __x86_64__
#define CLOBBER(reg) __asm__ volatile("mov $-1, %%" reg ::: reg)
#else
#define CLOBBER(reg) ((void)0)
#endif

/* inline asm that clobbers caller-saved registers: none of them given */
static long asm_clobbers(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, k = 9, i;
    for (i = 0; i < n; i++) {
        a += i; CLOBBER("rsi");
        b += a; CLOBBER("rdi");
        c += b; CLOBBER("r8");
        d += c; CLOBBER("r9");
        e += d; CLOBBER("r10");
        f += e; g ^= f; h += g; k ^= h;
    }
    return a + b + c + d + e + f + g + h + k;
}

/* inline asm asking for rsi and rdi by name (S, D), and r operands */
static long asm_sd(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, k = 9, i;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        long r, q;
        __asm__("lea 1(%1), %0" : "=S"(r) : "D"(i));
        __asm__("lea 2(%1), %0" : "=D"(q) : "S"(r));
        a += r + q;
        __asm__("add %1, %0" : "+r"(b) : "r"(a));
#else
        a += (i + 1) + (i + 3);
        b += a;
#endif
        c += b; d ^= c; e += d; f ^= e; g += f; h ^= g; k += h;
    }
    return a + b + c + d + e + f + g + h + k;
}

/* alloca and a VLA (calls: alloca; the VLA none without bound checks) */
static long with_alloca(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    long *p = alloca(n * sizeof *p);
    for (i = 0; i < n; i++)
        p[i] = i * a;
    for (i = 0; i < n; i++) {
        a += p[i]; b ^= a; c += b; d ^= c; e += d; f ^= e; g += f; h ^= g;
    }
    return a + b + c + d + e + f + g + h;
}
static long with_vla(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    long v[n];
    for (i = 0; i < n; i++)
        v[i] = i * 3 + a;
    for (i = 0; i < n; i++) {
        a += v[i]; b ^= a; c += b; d ^= c; e += d; f ^= e; g += f; h ^= g;
    }
    return a + b + c + d + e + f + g + h;
}

/* long double (x87, no call) and its conversions; unsigned long long <->
   floating (helpers: calls) */
static long ldouble(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, i;
    long double x = 1.5L, y = 0.25L;
    for (i = 0; i < n; i++) {
        x = x * 1.25L + y; y += (long double)a / 8;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += (long)x % 7;
    }
    return a + b + c + d + e + f + g + (long)(x * 100) + (long)(y * 10);
}
static long ldouble_ull(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, i;
    unsigned long long u = 0x8000000000000123ull;
    double x = 0;
    long double lx = 0;
    for (i = 0; i < n; i++) {
        x += (double)u / 1e18; lx += (long double)(u >> 12); /* exact in every long double */
        u = (unsigned long long)(x * 1e15) + 0x8000000000000000ull;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += (long)(u % 13);
    }
    return a + b + c + d + e + f + g + (long)(x * 1000) + (long)(lx / 1e9L)
        + (long)(unsigned long long)(lx * 256);
}

/* bitfields */
struct bf { unsigned a : 3, b : 7; signed c : 5; unsigned long d : 40; };
static long bitfields(struct bf *p, int n)
{
    long s = 0, a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, i;
    for (i = 0; i < n; i++) {
        p->a += i; p->b ^= a; p->c -= b; p->d += c * 1000003;
        s += p->a + p->b + p->c + (long)p->d;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += s;
    }
    return s + a + b + c + d + e + f + g;
}

/* setjmp: no register variables at all */
static jmp_buf jb;
static long with_setjmp(int n)
{
    volatile long r = 0;
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, i;
    if (setjmp(jb) == 0) {
        for (i = 0; i < n; i++) {
            a += b; b ^= c; c += d; d ^= e; e += f; f ^= a;
        }
        r = a + b + c + d + e + f;
        longjmp(jb, 1);
    }
    return r;
}

/* a pointer to a local: that one in the frame, the others in registers */
static long addr_taken(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    long *p = &d;
    for (i = 0; i < n; i++) {
        a += b; b ^= c; c += *p; *p ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h;
}

/* a call only in dead code (still a call to pass 1: no leaf) */
static long dead_call(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
        if (0)
            mix(a);
    }
    return a + b + c + d + e + f + g + h;
}
static long dead_call2(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h;
    mix(b);
}

/* recursion: a call */
static long rec(long n, long a, long b, long c, long d, long e)
{
    long f = a + b, g = c + d, h = e + n, i;
    for (i = 0; i < 3; i++) {
        a += f; b ^= g; c += h; d ^= a; e += b;
    }
    if (n <= 0)
        return a + b + c + d + e + f + g + h;
    return rec(n - 1, a & 0xffff, b & 0xffff, c & 0xffff, d & 0xffff, e & 0xffff) + a;
}

/* compound literals, an aligned local, cleanups (no leaf) */
static long compound(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        long *p = (long[4]){ a, b, c, d };
        a += p[i & 3]; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h + (int){ 5 };
}
static long aligned_local(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    _Alignas(64) long buf[4] = { 1, 2, 3, 4 };
    for (i = 0; i < n; i++) {
        a += buf[i & 3]; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
        buf[i & 3] = a;
    }
    return a + b + c + d + e + f + g + h + ((unsigned long)buf & 63);
}
static long cleaned;
static void cleanup_long(long *p) { cleaned += *p; }
static long with_cleanup(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        long t __attribute__((cleanup(cleanup_long))) = a;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= t;
    }
    return a + b + c + d + e + f + g + h;
}

/* switch, computed goto, statement expressions */
static long control(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        switch ((a + i) % 7) {
        case 0: a += b; break;
        case 1: b ^= c; /* fall through */
        case 2: c += d; break;
        case 3: d ^= ({ long t = e + f; t * 3; }); break;
        case 4: e += f; break;
        case 5: f ^= g; break;
        default: g += h; break;
        }
        h ^= a + b;
        a += i;
    }
#if defined __GNUC__ || defined __PECC__
    {
        static void *tab[] = { &&l0, &&l1, &&l2 };
        long k = 0;
        i = 0;
    again:
        goto *tab[i % 3];
    l0: a += 5; goto next;
    l1: b ^= 7; goto next;
    l2: c += 11;
    next:
        if (++k < 7) { i += a; goto again; }
    }
#endif
    return a + b + c + d + e + f + g + h;
}

/* atomics (calls to helpers in pecc) */
static long atomics(long *p, int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        __atomic_fetch_add(p, a, __ATOMIC_SEQ_CST);
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h + *p;
}

/* memcpy and memset by name, and string functions: calls */
static long libcalls(char *buf, int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        memset(buf, (int)a & 0x7f, 8);
        memcpy(buf + 8, buf, 8);
        a += b + buf[3] + (long)strlen("leaf"); b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a;
    }
    return a + b + c + d + e + f + g + h;
}

/* a function pointer parameter called: a call */
static long via_pointer(long (*fp)(int), int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, i;
    for (i = 0; i < n; i++) {
        a += fp((int)i); b ^= a; c += b; d ^= c; e += d; f ^= e;
    }
    return a + b + c + d + e + f;
}
static long sq(int x) { return (long)x * x; }

/* globals (-run gives no thread-locals) */
static long glob[4];
static long tls_v = 3;
static long globals(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        glob[i & 3] += a; tls_v += b;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= a ^ tls_v;
    }
    return a + b + c + d + e + f + g + h + glob[0] + glob[1] + tls_v;
}

/* the same variables reused through pointers to them (arrays, aliasing) */
static long arrays(int n)
{
    long arr[8] = { 0 };
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, i;
    for (i = 0; i < n; i++) {
        arr[i & 7] += a; arr[(i + 3) & 7] ^= arr[i & 7] + b;
        a += b; b ^= c; c += d; d ^= e; e += f; f ^= g; g += h; h ^= arr[(i * 5) & 7];
    }
    return a + b + c + d + e + f + g + h + arr[1] + arr[6];
}

int main(void)
{
    u64 v[16];
    u32 w[16];
    u64 p[10], q[10];
    struct big bi = { { 1, 2, 3, 4, 5, 6, 7, 8, 9 } }, bo;
    struct two t2;
    struct bf bfs = { 1, 2, 3, 4 };
    long at = 10;
    char buf[32];
    int i;

    for (i = 0; i < 16; i++)
        v[i] = (u64)i * 0x9e3779b97f4a7c15ull, w[i] = (u32)i * 0x9e3779b9u;
    g16(v, 12);
    for (i = 0; i < 16; i++)
        mix(v[i]);
    printf("g16 %lx\n", hash);
    printf("sha8 %x\n", sha8(w, 64));
    printf("params6 %lu\n", (unsigned long)params6(1, -2, 3000000000L, -4, 5, 77));
    printf("params_mixed %ld\n", params_mixed(-100, 60000, -7, 4000000000u, -32000, 250));
    printf("narrow %d\n", narrow(37));
    printf("divmod %ld\n", divmod(1000000007, -37, 0xfedcba9876543210ul, 123457));
    printf("divmod32 %d\n", divmod32(-2000000000, 37));
    printf("shifts %lx\n", (unsigned long)shifts(0x0123456789abcdefull, 0xdeadbeef, 40));
    printf("deep %lx\n", (unsigned long)deep(3, -5, 7, 11, -13, 17));
    for (i = 0; i < 10; i++)
        p[i] = i * 7 - 3, q[i] = 100 - i * i;
    printf("deep_index %lx\n", (unsigned long)deep_index(p, q, 10));
    printf("copies %ld\n", copies(&bo, &bi, 13));
    t2 = ret_two(5, 9);
    printf("ret_two %ld %ld\n", t2.a, t2.b);
    bo = ret_big(4);
    printf("ret_big %ld %ld\n", bo.v[0], bo.v[8]);
    printf("va_sum %ld\n", va_sum(5, 1L, 20L, 300L, 4000L, 50000L));
    printf("va_none %ld\n", va_none(6, 1, 2, 3));
    printf("asm_clobbers %ld\n", asm_clobbers(9));
    printf("asm_sd %ld\n", asm_sd(9));
    printf("with_alloca %ld\n", with_alloca(11));
    printf("with_vla %ld\n", with_vla(11));
    printf("ldouble %ld\n", ldouble(9));
    printf("ldouble_ull %ld\n", ldouble_ull(6));
    printf("bitfields %ld\n", bitfields(&bfs, 9));
    printf("with_setjmp %ld\n", with_setjmp(5));
    printf("addr_taken %ld\n", addr_taken(9));
    printf("dead_call %ld %ld\n", dead_call(9), dead_call2(9));
    printf("rec %ld\n", rec(5, 1, 2, 3, 4, 5));
    printf("compound %ld\n", compound(9));
    printf("aligned_local %ld\n", aligned_local(9));
    cleaned = 0;
    at = with_cleanup(9);
    printf("with_cleanup %ld %ld\n", at, cleaned);
    at = 10;
    printf("control %ld\n", control(20));
    printf("atomics %ld\n", atomics(&at, 7));
    printf("libcalls %ld\n", libcalls(buf, 5));
    printf("via_pointer %ld\n", via_pointer(sq, 6));
    printf("globals %ld\n", globals(9));
    printf("arrays %ld\n", arrays(13));
    return 0;
}
