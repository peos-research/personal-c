/* PECC's runtime library: the arithmetic helpers */
#define W_TYPE_SIZE   32
#define BITS_PER_UNIT 8

typedef int Wtype;
typedef unsigned int UWtype;
typedef unsigned int USItype;
typedef long long DWtype;
typedef unsigned long long UDWtype;

struct DWstruct {
    Wtype low, high;
};

typedef union
{
  struct DWstruct s;
  DWtype ll;
} DWunion;

typedef long double XFtype;
#define WORD_SIZE (sizeof (Wtype) * BITS_PER_UNIT)
#define HIGH_WORD_COEFF (((UDWtype) 1) << WORD_SIZE)

/* the following deal with IEEE single-precision numbers */
#define EXCESS          126
#define SIGNBIT         0x80000000
#define HIDDEN          (1 << 23)
#define SIGN(fp)        ((fp) & SIGNBIT)
#define EXP(fp)         (((fp) >> 23) & 0xFF)
#define MANT(fp)        (((fp) & 0x7FFFFF) | HIDDEN)
#define PACK(s,e,m)     ((s) | ((e) << 23) | (m))

/* the following deal with IEEE double-precision numbers */
#define EXCESSD         1022
#define HIDDEND         (1 << 20)
#define EXPD(fp)        (((fp.l.upper) >> 20) & 0x7FF)
#define SIGND(fp)       ((fp.l.upper) & SIGNBIT)
#define MANTD(fp)       (((((fp.l.upper) & 0xFFFFF) | HIDDEND) << 10) | \
                                (fp.l.lower >> 22))
#define HIDDEND_LL      ((long long)1 << 52)
#define MANTD_LL(fp)    ((fp.ll & (HIDDEND_LL-1)) | HIDDEND_LL)
#define PACKD_LL(s,e,m) (((long long)((s)+((e)<<20))<<32)|(m))

/* the following deal with x86 long double-precision numbers */
#define EXCESSLD        16382
#define EXPLD(fp)       (fp.l.upper & 0x7fff)
#define SIGNLD(fp)      ((fp.l.upper) & 0x8000)

/* only for x86 */
union ldouble_long {
    long double ld;
    struct {
        unsigned long long lower;
        unsigned short upper;
    } l;
};

union double_long {
    double d;
#if 1
    struct {
        unsigned int lower;
        int upper;
    } l;
#else
    struct {
        int upper;
        unsigned int lower;
    } l;
#endif
    long long ll;
};

union float_long {
    float f;
    unsigned int l;
};

/* XXX: we don't support several builtin supports for now */

/* XXX: fix pecc's code generator to do this instead */
float __floatundisf(unsigned long long a)
{
    DWunion uu;
    XFtype r;

    uu.ll = a;
    if (uu.s.high >= 0) {
        return (float)uu.ll;
    } else {
        r = (XFtype)uu.ll;
        r += 18446744073709551616.0;
        return (float)r;
    }
}

double __floatundidf(unsigned long long a)
{
    DWunion uu;
    XFtype r;

    uu.ll = a;
    if (uu.s.high >= 0) {
        return (double)uu.ll;
    } else {
        r = (XFtype)uu.ll;
        r += 18446744073709551616.0;
        return (double)r;
    }
}

long double __floatundixf(unsigned long long a)
{
    DWunion uu;
    XFtype r;

    uu.ll = a;
    if (uu.s.high >= 0) {
        return (long double)uu.ll;
    } else {
        r = (XFtype)uu.ll;
        r += 18446744073709551616.0;
        return (long double)r;
    }
}

unsigned long long __fixunssfdi (float a1)
{
    register union float_long fl1;
    register int exp;
    register unsigned long long l;

    fl1.f = a1;

    if (fl1.l == 0)
        return (0);

    exp = EXP (fl1.l) - EXCESS - 24;
    l = MANT(fl1.l);

    if (exp >= 41)
        return 1ULL << 63;
    else if (exp >= 0)
        l <<= exp;
    else if (exp >= -23)
        l >>= -exp;
    else
        return 0;
    if (SIGN(fl1.l))
        l = (unsigned long long)-l;
    return l;
}

long long __fixsfdi (float a1)
{
    long long ret; int s;
    ret = __fixunssfdi((s = a1 >= 0) ? a1 : -a1);
    return s ? ret : -ret;
}

unsigned long long __fixunsdfdi (double a1)
{
    register union double_long dl1;
    register int exp;
    register unsigned long long l;

    dl1.d = a1;

    if (dl1.ll == 0)
        return (0);

    exp = EXPD (dl1) - EXCESSD - 53;
    l = MANTD_LL(dl1);

    if (exp >= 12)
        return 1ULL << 63; /* overflow result (like gcc, somewhat) */
    else if (exp >= 0)
        l <<= exp;
    else if (exp >= -52)
        l >>= -exp;
    else
        return 0;
    if (SIGND(dl1))
        l = (unsigned long long)-l;
    return l;
}

long long __fixdfdi (double a1)
{
    long long ret; int s;
    ret = __fixunsdfdi((s = a1 >= 0) ? a1 : -a1);
    return s ? ret : -ret;
}

unsigned long long __fixunsxfdi (long double a1)
{
    register union ldouble_long dl1;
    register int exp;
    register unsigned long long l;

    dl1.ld = a1;

    if (dl1.l.lower == 0 && dl1.l.upper == 0)
        return (0);

    exp = EXPLD (dl1) - EXCESSLD - 64;
    l = dl1.l.lower;
    if (exp > 0)
        return 1ULL << 63;
    if (exp < -63)
        return 0;
    l >>= -exp;
    if (SIGNLD(dl1))
        l = (unsigned long long)-l;
    return l;
}

long long __fixxfdi (long double a1)
{
    long long ret; int s;
    ret = __fixunsxfdi((s = a1 >= 0) ? a1 : -a1);
    return s ? ret : -ret;
}

#if defined __x86_64__
/* __int128 (peccgen.c's gen_opq): a struct of two 64-bit words passes and
   returns in the same registers as gcc's TImode, so these are its
   __ashlti3, __divti3, __floattidf ... */
typedef struct { unsigned long long lo, hi; } TIw;

static TIw ti_neg(TIw a)
{
    TIw r;
    r.lo = -a.lo, r.hi = -a.hi - (a.lo != 0);
    return r;
}

TIw __ashlti3(TIw a, int c)
{
    TIw r;
    c &= 127;
    if (c == 0)
        return a;
    if (c >= 64)
        r.hi = a.lo << (c - 64), r.lo = 0;
    else
        r.hi = a.hi << c | a.lo >> (64 - c), r.lo = a.lo << c;
    return r;
}

static TIw ti_shr(TIw a, int c, int arith)
{
    TIw r;
    unsigned long long s = arith && (a.hi >> 63) ? ~0ull : 0;
    c &= 127;
    if (c == 0)
        return a;
    if (c >= 64) {
        r.lo = c == 64 ? a.hi : arith ? (unsigned long long)((long long)a.hi >> (c - 64)) : a.hi >> (c - 64);
        r.hi = s;
    } else {
        r.lo = a.lo >> c | a.hi << (64 - c);
        r.hi = arith ? (unsigned long long)((long long)a.hi >> c) : a.hi >> c;
    }
    return r;
}

TIw __lshrti3(TIw a, int c) { return ti_shr(a, c, 0); }
TIw __ashrti3(TIw a, int c) { return ti_shr(a, c, 1); }

static int ti_ult(TIw a, TIw b)
{
    return a.hi != b.hi ? a.hi < b.hi : a.lo < b.lo;
}

/* unsigned a / b and a % b: a divisor of 64 bits with the dividend's high
   word below it by two divq, else bit by bit */
static TIw ti_udivmod(TIw a, TIw b, TIw *rem)
{
    TIw q = { 0, 0 }, r = { 0, 0 };
    int i;
    if (b.hi == 0) {
        unsigned long long h = a.hi % b.lo, ql, rl;
        q.hi = a.hi / b.lo;
        __asm__("divq %4" : "=a"(ql), "=d"(rl) : "a"(a.lo), "d"(h), "r"(b.lo));
        q.lo = ql, r.lo = rl;
        *rem = r;
        return q;
    }
    for (i = 127; i >= 0; i--) {
        r.hi = r.hi << 1 | r.lo >> 63, r.lo <<= 1;
        r.lo |= (i >= 64 ? a.hi >> (i - 64) : a.lo >> i) & 1;
        if (!ti_ult(r, b)) {
            unsigned long long lo = r.lo - b.lo;
            r.hi = r.hi - b.hi - (r.lo < b.lo), r.lo = lo;
            if (i >= 64)
                q.hi |= 1ull << (i - 64);
            else
                q.lo |= 1ull << i;
        }
    }
    *rem = r;
    return q;
}

TIw __udivti3(TIw a, TIw b) { TIw r; return ti_udivmod(a, b, &r); }
TIw __umodti3(TIw a, TIw b) { TIw r; ti_udivmod(a, b, &r); return r; }

TIw __divti3(TIw a, TIw b)
{
    TIw r;
    int na = a.hi >> 63, nb = b.hi >> 63;
    TIw q = ti_udivmod(na ? ti_neg(a) : a, nb ? ti_neg(b) : b, &r);
    return na != nb ? ti_neg(q) : q;
}

TIw __modti3(TIw a, TIw b)
{
    TIw r;
    int na = a.hi >> 63;
    ti_udivmod(na ? ti_neg(a) : a, b.hi >> 63 ? ti_neg(b) : b, &r);
    return na ? ti_neg(r) : r;
}

/* to floating: the top 64 significant bits, the rest a sticky bit (one
   rounding), times a power of two */
static double ti_u2d(TIw a)
{
    unsigned long long m;
    int s = 0;
    double d;
    if (a.hi == 0)
        return (double)a.lo;
    while (!(a.hi >> 63))
        a.hi = a.hi << 1 | a.lo >> 63, a.lo <<= 1, s++;
    m = a.hi | (a.lo != 0);
    d = (double)m;
    for (s = 64 - s; s > 0; s--)
        d *= 2.0;
    return d;
}

static float ti_u2f(TIw a)
{
    unsigned long long m;
    int s = 0;
    float f;
    if (a.hi == 0)
        return (float)a.lo;
    while (!(a.hi >> 63))
        a.hi = a.hi << 1 | a.lo >> 63, a.lo <<= 1, s++;
    m = a.hi | (a.lo != 0);
    f = (float)m;
    for (s = 64 - s; s > 0; s--)
        f *= 2.0f;
    return f;
}

double __floatuntidf(TIw a) { return ti_u2d(a); }
float __floatuntisf(TIw a) { return ti_u2f(a); }
double __floattidf(TIw a) { return a.hi >> 63 ? -ti_u2d(ti_neg(a)) : ti_u2d(a); }
float __floattisf(TIw a) { return a.hi >> 63 ? -ti_u2f(ti_neg(a)) : ti_u2f(a); }

/* a long double holds each half as it is: the sum rounds once */
long double __floatuntixf(TIw a)
{
    return (long double)a.hi * 18446744073709551616.0L + (long double)a.lo;
}

long double __floattixf(TIw a)
{
    return (long double)(long long)a.hi * 18446744073709551616.0L + (long double)a.lo;
}

/* from floating: whole multiples of 2^64 and the rest (both exact for a
   value that large) */
TIw __fixunsdfti(double d)
{
    TIw r = { 0, 0 };
    if (!(d >= 1.0))
        return r;
    if (d >= 18446744073709551616.0) {
        r.hi = (unsigned long long)(d / 18446744073709551616.0);
        d -= (double)r.hi * 18446744073709551616.0;
    }
    r.lo = (unsigned long long)d;
    return r;
}

TIw __fixdfti(double d)
{
    return d < 0 ? ti_neg(__fixunsdfti(-d)) : __fixunsdfti(d);
}

TIw __fixunsxfti(long double d)
{
    TIw r = { 0, 0 };
    if (!(d >= 1.0L))
        return r;
    if (d >= 18446744073709551616.0L) {
        r.hi = (unsigned long long)(d / 18446744073709551616.0L);
        d -= (long double)r.hi * 18446744073709551616.0L;
    }
    r.lo = (unsigned long long)d;
    return r;
}

TIw __fixxfti(long double d)
{
    return d < 0 ? ti_neg(__fixunsxfti(-d)) : __fixunsxfti(d);
}

TIw __fixunssfti(float f) { return __fixunsdfti(f); }
TIw __fixsfti(float f) { return __fixdfti(f); }
#endif

/* -fcheck-bounds (PECC-RELIABILITY.md CR7): an index past its
   array. A C library's __pecc_bounds_report, where it has one, says so
   and stops the program; without it
   (a Linux program) the line goes to stderr by write. Then a trap. Both
   weak: libpecc1 is linked into everything pecc links, freestanding. */
extern void __pecc_bounds_report(const char *file, int line, unsigned long long i, unsigned long long n)
    __attribute__((weak));
extern long write(int fd, const void *p, unsigned long n) __attribute__((weak));

static char *bf_dec(char *p, unsigned long long v)
{
    char t[24];
    int k = 0;
    do
        t[k++] = (char)('0' + v % 10);
    while ((v /= 10));
    while (k)
        *p++ = t[--k];
    return p;
}

static char *bf_str(char *p, const char *s, const char *end)
{
    while (*s && p < end)
        *p++ = *s++;
    return p;
}

__attribute__((noreturn)) void __pecc_bounds_fail(const char *file, int line, unsigned long long i,
                                                  unsigned long long n)
{
    if (__pecc_bounds_report)
        __pecc_bounds_report(file, line, i, n);
    else if (write) {
        char b[600], *p = b;
        p = bf_str(p, file, b + 400);
        *p++ = ':';
        p = bf_dec(p, (unsigned long long)line);
        p = bf_str(p, ": index out of range (", b + 560);
        p = bf_dec(p, i);
        p = bf_str(p, ", length ", b + 580);
        p = bf_dec(p, n);
        *p++ = ')';
        *p++ = '\n';
        write(2, b, (unsigned long)(p - b));
    }
    for (;;)
        __asm__ __volatile__("ud2");    /* (a trap: SIGILL, the OS's invalid opcode) */
}

/* -fcheck-undefined and -fcheck-overflow (CR8 there): a shift's count, and a
   signed operation (op: its character, 'n' a unary minus of b; 256 more: of
   64 bits). */

static char *cf_place(char *b, const char *file, int line, const char *what)
{
    char *p = bf_str(b, file, b + 400);
    *p++ = ':';
    p = bf_dec(p, (unsigned long long)line);
    return bf_str(p, what, b + 500);
}

static char *cf_value(char *p, long long v)
{
    if (v < 0)
        *p++ = '-';
    return bf_dec(p, v < 0 ? -(unsigned long long)v : (unsigned long long)v);
}

/* the line b, up to p (room for one more), said; then the end */
static __attribute__((noreturn)) void cf_stop(const char *b, char *p)
{
    *p = 0;
    if (write)
        write(2, b, (unsigned long)(p - b));
    for (;;)
        __asm__ __volatile__("ud2");
}

__attribute__((noreturn)) void __pecc_shift_fail(const char *file, int line, long long count, int width)
{
    char b[600], *p = cf_place(b, file, line, ": shift count out of range (");
    p = cf_value(p, count);
    p = bf_str(p, ", width ", b + 590);
    p = cf_value(p, width);
    cf_stop(b, bf_str(p, ")\n", b + 599));
}

__attribute__((noreturn)) void __pecc_overflow_fail(const char *file, int line, long long a, long long b, int op)
{
    char s[600], *p = cf_place(s, file, line, ": signed overflow (");
    if ((op & 255) == 'n') {
        *p++ = '-', *p++ = '(';
        p = cf_value(p, b);
        *p++ = ')';
    } else {
        p = cf_value(p, a);
        *p++ = ' ', *p++ = (char)op, *p++ = ' ';
        p = cf_value(p, b);
    }
    cf_stop(s, bf_str(p, op & 256 ? ", 64 bits)\n" : ", 32 bits)\n", s + 599));
}
