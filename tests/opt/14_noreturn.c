/* OPTI_NORETURN, OPTI_COLD, OPTI_SHORTJMP (pecc, phase TO):
   c ? x : f(...) with f noreturn, Personal C's checked index and its
   check-first form, taken and not taken (f leaves by longjmp, so the
   cold code runs and its arguments are checked), with values live in
   registers around it, every type of x, conditions of every kind; and
   loops whose jump back is short or long. The output is gcc's.
   _Noreturn before the headers: in C99 (pecc's default) glibc's
   <sys/cdefs.h> defines it away; the attribute after them. */
typedef __SIZE_TYPE__ pc_size;
_Noreturn pc_size pc_oob(const char *where, pc_size i, pc_size n);
#include <stdio.h>
#include <setjmp.h>
#include <string.h>

static jmp_buf env;
static int fails;

__attribute__((noreturn)) void pc_oob_v(const char *where, pc_size i, pc_size n);
__attribute__((noreturn)) int die_i(int a, long b, double d);
__attribute__((noreturn)) double die_d(int a);
__attribute__((noreturn)) int die_attr(const char *s, int a, int b, int c, int d, int e, int f, int g);
struct big { long a, b, c; };
__attribute__((noreturn)) struct big die_big(int a);

pc_size pc_oob(const char *where, pc_size i, pc_size n)
{
    printf("  oob %s: %lu of %lu\n", where, (unsigned long)i, (unsigned long)n);
    fails++;
    longjmp(env, 1);
}
void pc_oob_v(const char *where, pc_size i, pc_size n)
{
    printf("  oob_v %s: %lu of %lu\n", where, (unsigned long)i, (unsigned long)n);
    fails++;
    longjmp(env, 2);
}
int die_i(int a, long b, double d)
{
    printf("  die_i %d %ld %.2f\n", a, b, d != d ? -1.0 : d); /* (a NaN's sign differs by CPU) */
    longjmp(env, 3);
}
double die_d(int a)
{
    printf("  die_d %d\n", a);
    longjmp(env, 4);
}
int die_attr(const char *s, int a, int b, int c, int d, int e, int f, int g)
{
    printf("  die_attr %s %d %d %d %d %d %d %d\n", s, a, b, c, d, e, f, g);
    longjmp(env, 5);
}
struct big die_big(int a)
{
    printf("  die_big %d\n", a);
    longjmp(env, 6);
}

#define IX(a, i) (a)[(pc_size)(i) < sizeof(a) / sizeof((a)[0]) ? (pc_size)(i) \
                     : pc_oob("ix", (i), sizeof(a) / sizeof((a)[0]))]
#define CHK(i, n) ((pc_size)(i) < (n) ? (void)0 : pc_oob_v("chk", (i), (n)))

struct range { unsigned min, max; };
struct field { unsigned char pad[3]; unsigned char n; struct range r[16]; };

/* the shape of lib/hid's hid_field_usage, both ways */
unsigned usage_today(const struct field *f, unsigned i)
{
    unsigned long k = i;
    if (!f->n)
        return 0;
    for (unsigned r = 0; r < f->n; r++) {
        unsigned long span = (unsigned long)IX(f->r, r).max - IX(f->r, r).min + 1;
        if (k < span)
            return IX(f->r, r).min + (unsigned)k;
        k -= span;
    }
    return IX(f->r, f->n - 1).max;
}

unsigned usage_first(const struct field *f, unsigned i)
{
    unsigned long k = i;
    if (!f->n)
        return 0;
    for (unsigned r = 0; r < f->n; r++) {
        unsigned long span = (CHK(r, 16), f->r[r]).max - (CHK(r, 16), f->r[r]).min + 1;
        if (k < span)
            return (CHK(r, 16), f->r[r]).min + (unsigned)k;
        k -= span;
    }
    return (CHK(f->n - 1, 16), f->r[f->n - 1]).max;
}

/* many values live across the checks: deep expressions */
long deep(int *a, int *b, long *c, int i, int j, int k)
{
    int la[8], lb[8];
    for (int q = 0; q < 8; q++)
        la[q] = a[q] * 3, lb[q] = b[q] - 1;
    return a[i] * (b[j] + IX(la, k) * (c[i] - IX(lb, j) + (a[j] ^ IX(la, i + 1))))
         + (IX(lb, k) << 2) - IX(la, j) * IX(lb, i);
}

/* x of every type, f of other types */
static volatile int vol = 7;
struct big gbig = { 1, 2, 3 };
signed char gch[4] = { -5, 6, -7, 8 };
short gsh[3] = { -300, 301, -302 };

void types(int i)
{
    double d = i < 3 ? i * 1.5 : die_d(i);
    printf("  d %.2f\n", d);
    int n = i < 3 ? i - 10 : die_i(i, -i * 100000000000L, i / 4.0);
    printf("  n %d\n", n);
    long l = i < 3 ? (long)i << 40 : die_i(i, 2, 3.0);
    printf("  l %ld\n", l);
    signed char c = IX(gch, i);
    short s = IX(gsh, i);
    printf("  c %d s %d\n", c, s);
    int cmp = i < 3 ? (i < 2) : die_i(1, 2, 3);
    printf("  cmp %d\n", cmp);
    int v = i < 3 ? vol : die_i(i, 0, 0);
    printf("  vol %d\n", v);
    long bb = (i < 3 ? gbig : die_big(i)).b;
    printf("  big.b %ld\n", bb);
    const char *p = i < 3 ? "yes" : (const char *)pc_oob("ptr", i, 3);
    printf("  p %s\n", p);
    unsigned char uc = i < 3 ? (unsigned char)(200 + i) : die_i(i, 1, 1);
    printf("  uc %u\n", uc);
    float fl = i < 3 ? 2.5f * i : die_d(i);
    printf("  fl %.2f\n", fl);
    _Bool bo = i < 3 ? i : die_i(i, 0, 0);
    printf("  bo %d\n", bo);
}

/* conditions of every kind */
static int calls;
static int side(int x) { calls++; return x; }

void conds(int i, double x)
{
    int a[5] = { 10, 11, 12, 13, 14 };
    printf("  and %d\n", (i >= 0 && i < 5) ? a[i] : die_i(i, 1, 0));
    printf("  or %d\n", (i < 0 || i >= 5) ? die_i(i, 2, 0) : a[i]);
    printf("  fp %d\n", x < 2.5 ? (int)x : die_i(i, 3, x));
    printf("  fpne %d\n", x != 7.0 ? 1 : die_i(i, 4, x));
    printf("  side %d\n", (unsigned)side(i) < 5 ? a[side(i)] : die_i(side(i), 5, 0));
    int j = i;
    printf("  inc %d\n", (unsigned)j++ < 5 ? a[j - 1] : die_i(j, 6, 0));
    printf("  not %d\n", !(i - 4) ? 99 : (unsigned)i < 5 ? a[i] : die_i(i, 7, 0));
    printf("  nest %d\n", (unsigned)i < 5 ? (i > 1 ? a[i] : die_i(i, 8, 0)) : die_i(i, 9, 0));
    printf("  args %d\n", (unsigned)i < 5 ? a[i] : die_i(side(i) + side(2) * a[0], (long)x * side(3), x + 1));
    printf("  both %d\n", i == 99 ? die_i(1, 1, 1) : (unsigned)i < 5 ? a[i] : die_i(2, 2, 2));
    printf("  calls %d\n", calls);
}

/* a call with many arguments in the cold code, values in registers */
int many(int *p, int i)
{
    int s = p[0] + p[1];
    int t = (i < 4 ? p[i] : die_attr("many", s, p[0], p[1], p[2], p[3], i, s * 2)) + s;
    return t * 2 + (i < 3 ? p[i + 1] : die_attr("again", t, s, i, 0, 0, 0, 0));
}

/* in conditions of if and loops, as an argument, in a return */
int flow(int *a, int n)
{
    int s = 0, i = 0;
    while ((CHK(i, 6), i < n) && a[i] > 0)
        s += a[i++];
    do {
        s += (CHK(i, 6), a[i]);
        i++;
    } while (i < n);
    if ((CHK(n - 1, 6), a[n - 1]) > 3)
        s++;
    for (int k = 0; k < n; k++)
        s += IX(((int[6]){ 1, 2, 3, 4, 5, 6 }), k);
    return s + (n < 6 ? n : (int)pc_oob("ret", n, 6));
}

/* a global pointer and index through memory, a store between */
int gidx;
int garr[4] = { 40, 41, 42, 43 };
int *gp = garr;
int mem(int i)
{
    gidx = i;
    int r = gp[(pc_size)gidx < 4 ? (pc_size)gidx : pc_oob("mem", gidx, 4)];
    gidx++;
    return r + gp[(pc_size)gidx < 4 ? (pc_size)gidx : pc_oob("mem2", gidx, 4)];
}

/* long double nearby: left as -O0 makes it */
long double ld(int i, long double x)
{
    return x * 2 + (i < 3 ? (long double)i : die_d(i));
}

/* loops: short and long jumps back, while, for, do */
unsigned long loops(int n)
{
    unsigned long s = 0;
    for (int i = 0; i < n; i++)
        s += i;
    int j = 0;
    while (j < n)
        s ^= j++ * 3;
    do
        s += n;
    while (--n > 0);
    for (int i = 0; i < 3; i++) {
        /* a long body: the jump back takes six bytes */
        s += i * 7; s ^= s >> 3; s += i * 11; s ^= s << 2; s += i * 13; s ^= s >> 5;
        s += i * 17; s ^= s << 1; s += i * 19; s ^= s >> 7; s += i * 23; s ^= s << 3;
        s += i * 29; s ^= s >> 2; s += i * 31; s ^= s << 4; s += i * 37; s ^= s >> 6;
        s += i * 41; s ^= s << 5; s += i * 43; s ^= s >> 1; s += i * 47; s ^= s << 6;
    }
    for (double d = 0; d < 3; d += 1)
        s += (long)d;
    for (int i = 0; i < 4 && s > 0; i++)
        s -= 1;
    return s;
}

/* OPTI_CHECKS: the same check again is known only while its register is
   unchanged and no label came between; each of these r changes or a
   label comes, so the check after it must still fail when r is out */
unsigned t16[16] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
#define T16(i) t16[(pc_size)(i) < 16 ? (pc_size)(i) : pc_oob("t16", (i), 16)]
unsigned facts(unsigned r, unsigned k)
{
    unsigned s = T16(r);
    s += T16(r) * 2;                    /* known */
    s += (T16(r) + T16(r)) * T16(r);    /* known, in one expression */
    r += k & 3;                         /* a store */
    s += T16(r);
    if (k & 4)
        r = r + 2;                      /* a store on one path, a label after */
    s += T16(r);
    r++;                                /* in place */
    s += T16(r);
    r = r * 1;                          /* a store of the same value */
    s += T16(r) + T16(r);
    switch (k & 3) {                    /* case labels */
    case 1:
        s += T16(r);
        r++;
        /* fall through */
    case 2:
        s += T16(r) * 3;
        break;
    default:
        s += T16(r) * 5;
    }
    if (k & 8)
        goto later;
again:
    s += T16(r);                        /* a label: checked again */
    if (r < 3 && (k & 16)) {
        r += 13;
        goto again;                     /* back into the middle */
    }
later:
    s += T16(r) * 7;
    __asm__("" : "=r"(r) : "0"(r + (k >> 5)));   /* asm writes r */
    s += T16(r) * 11;
    for (unsigned i = 0; i < 2; i++)    /* a loop's head is a label */
        s += T16(r + i);
    r += 1;
    return s + T16(r);
}

/* other types of the register: a byte, an int (sign extended: not
   noted), a long; and the same check against another bound */
unsigned facts2(unsigned char b, int i, unsigned long l)
{
    unsigned s = T16(b) + T16(b);
    b += 9;
    s += T16(b);
    s += T16(i) + T16(i);
    s += T16(l) + T16(l);
    l += 3;
    s += (pc_size)(l) < 18 ? (unsigned)l : (unsigned)pc_oob("l18", l, 18);
    s += T16(l);
    return s;
}

#define TRY(name, call) do { \
        printf("%s\n", name); \
        if (!setjmp(env)) { call; } else printf("  left\n"); \
    } while (0)

int main(void)
{
    struct field f;
    memset(&f, 0, sizeof f);
    f.n = 3;
    for (int r = 0; r < 16; r++)
        f.r[r].min = r * 10, f.r[r].max = r * 10 + r;
    for (unsigned i = 0; i < 9; i++) {
        unsigned u = usage_today(&f, i), v = usage_first(&f, i);
        printf("usage %u: %u %u\n", i, u, v);
    }
    f.n = 17; /* past the array: the checks fail */
    TRY("usage_today 17", printf("  %u\n", usage_today(&f, 1000)));
    TRY("usage_first 17", printf("  %u\n", usage_first(&f, 1000)));
    f.n = 0;
    TRY("usage 0", printf("  %u %u\n", usage_today(&f, 3), usage_first(&f, 3)));

    int a[8] = { 3, 1, 4, 1, 5, 9, 2, 6 }, b[8] = { 2, 7, 1, 8, 2, 8, 1, 8 };
    long c[8] = { 1, 1, 2, 3, 5, 8, 13, 21 };
    for (int i = 0; i < 3; i++)
        TRY("deep", printf("  %ld\n", deep(a, b, c, i, i + 2, 4 - i)));
    TRY("deep oob", printf("  %ld\n", deep(a, b, c, 7, 1, 2)));
    TRY("deep oob2", printf("  %ld\n", deep(a, b, c, 1, 1, 8)));

    for (int i = 0; i < 5; i++)
        TRY("types", types(i));
    for (int i = -1; i < 7; i++)
        TRY("conds", conds(i, i * 0.75));
    TRY("conds nan", conds(1, 0.0 / 0.0));

    int p[5] = { 5, 6, 7, 8, 9 };
    for (int i = 0; i < 6; i++)
        TRY("many", printf("  %d\n", many(p, i)));

    int fa[6] = { 1, 2, 3, 4, 5, 6 }, fb[6] = { 1, 2, -3, 4, 5, 6 };
    for (int n = 1; n < 8; n++) {
        TRY("flow", printf("  %d\n", flow(fa, n)));
        TRY("flow b", printf("  %d\n", flow(fb, n)));
    }
    for (int i = 0; i < 5; i++)
        TRY("mem", printf("  %d\n", mem(i)));
    for (int i = 0; i < 5; i++)
        TRY("ld", printf("  %.2Lf\n", ld(i, 1.25L)));
    for (int n = 0; n < 5; n++)
        printf("loops %d: %lu\n", n, loops(n));
    for (unsigned r = 0; r < 18; r += 1 + r / 4)
        for (unsigned k = 0; k < 64; k += 3) {
            printf("facts %u %u", r, k);
            if (!setjmp(env))
                printf(" = %u\n", facts(r, k));
        }
    for (int i = 0; i < 18; i += 4)
        TRY("facts2", printf("  %u\n", facts2(i, i - 2, i + 1)));
    printf("fails %d\n", fails);
    return 0;
}
