/* OPTI_INDEX (a[x + c] with the constant in the displacement, loop
   counters' ranges, p->a[i] with the struct's address read in place, the
   same base and index again), in the cases that break it: long and
   unsigned long indexes that wrap, int and unsigned indexes that must keep
   their 32-bit arithmetic (INT_MAX, INT_MIN, unsigned wrap), negative
   constants, loop counters that get no range (assigned in the body, a
   label in the loop, <= at the edge, a step or bound that is not a
   constant, declared before the loop and used after it), nested loops,
   counters near INT_MAX, char, short and struct elements, displacements
   beyond 32 bits, writes between two uses, volatile elements and indexes,
   struct members (nested, const, volatile, two-dimensional, after a call
   in the index), pointers to arrays. The expected output is gcc's. */
#include <stdio.h>
#include <string.h>
#include <limits.h>

typedef unsigned long u64;
struct blk { long pad; u64 a[32]; };
struct outer { int x; struct blk in; short s[8]; int m[4][4]; };
struct s12 { int a, b, c; };

static long larr[64];
static int iarr[64];
static short sarr[64];
static signed char carr[64];
static struct s12 sarr12[16];
static struct blk gblk;
static long gx = 5;

static unsigned long hash;
static void mix(unsigned long v) { hash = hash * 31 + v; }
static int ident(int v) { return v; }
static void bumpgx(void) { gx++; }

static void fill(void)
{
    int i;
    for (i = 0; i < 64; i++) {
        larr[i] = i * 1000003L - 77;
        iarr[i] = i * 7919 - 300;
        sarr[i] = (short)(i * 517 - 9000);
        carr[i] = (signed char)(i * 13 - 100);
    }
    for (i = 0; i < 16; i++)
        sarr12[i].a = i, sarr12[i].b = i * 3, sarr12[i].c = -i;
    for (i = 0; i < 32; i++)
        gblk.a[i] = (u64)i * 0x9e3779b97f4a7c15UL;
}

/* long and unsigned long: x + c wraps in 64 bits, as the address does */
static void longs(long *p, long x, unsigned long u)
{
    long *mid = larr + 32;
    mix(p[x + 3]);
    mix(p[x - 2]);
    mix(mid[x - 30]);           /* negative sum */
    mix(mid[-x + 0]);           /* not x + c: -O0 */
    mix(mid[u + 5]);            /* u = -3: wraps to 2 */
    mix(mid[u - 1]);            /* -4 */
    p[x + 1] = 11;
    mix(p[x + 1] + p[x + 2]);
    mix(larr[gx + 2]);          /* a global index */
    bumpgx();
    mix(larr[gx + 2]);
}

/* int and unsigned without a range: their 32-bit arithmetic */
static void ints(int x, unsigned u, int y, int z)
{
    unsigned char buf[16];
    int i;
    for (i = 0; i < 16; i++)
        buf[i] = (unsigned char)(i * 7);
    mix(iarr[x + 3]);
    mix(iarr[x - 1]);
    mix(buf[u + 3]);            /* u = 0xffffffff: u + 3 is 2 */
    mix(buf[u - 4294967295]);   /* an unsigned constant: 0 */
    mix(carr[y - 2147483600]);  /* y = INT_MAX - 40: 7 */
    mix(carr[z + 2147483647]);  /* z = INT_MIN + 3: 2 */
}

/* each loop in a function of its own, so that its counter gets a register */
static int c_range(void)
{
    int s = 0;
    for (int i = 0; i < 61; i++)        /* [0, 61] */
        s += iarr[i + 3] - iarr[i] + larr[i + 1] % 1000;
    return s;
}

static int c_le(void)
{
    int s = 0;
    for (int i = 0; i <= 32; i += 16)   /* <=, += 16 */
        s += sarr[i + 15] + sarr[i - 0] + carr[i + 31];
    return s;
}

static int c_neg(void)
{
    int s = 0;
    for (int i = 4; i < 60; i += 3)     /* negative displacements */
        s += iarr[i - 4] - carr[i - 3];
    return s;
}

static int c_body(void)
{
    int s = 0;
    for (int i = 0; i < 40; i++) {      /* assigned in the body: no range */
        s += iarr[i + 2];
        if (iarr[i] & 1)
            i++;
    }
    return s;
}

static int c_label(void)
{
    int s = 0;
    for (int i = 0; i < 30; i++) {      /* a label in the loop: no range */
        if (i == 5)
            goto skip;
        s += iarr[i + 1];
    skip:
        s ^= i;
    }
    return s;
}

static int c_case(void)
{
    int s = 0;
    for (int i = 0; i < 20; i++) {      /* a case label in it: no range */
        switch (iarr[i] & 3) {
        case 1: s += iarr[i + 3]; break;
        default: s -= iarr[i + 2];
        }
    }
    return s;
}

static int c_step(int step)
{
    int s = 0;
    for (int i = 0; i < 50; i += step)  /* a step not constant */
        s += iarr[i + 1];
    return s;
}

static int c_bound(int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)         /* a bound not constant */
        s += iarr[i + 2];
    return s;
}

static int c_after(void)
{
    int s = 0, j;
    for (j = 0; j < 10; j++)            /* declared before, used after */
        s += iarr[j + 1];
    return s + iarr[j + 3];
}

static int c_nested(void)
{
    int s = 0;
    for (int i = 0; i < 8; i++)
        for (int k = 0; k < 8; k += 2)
            s += iarr[i + 8] * (k + 1) + larr[k + 3] % 77 - carr[k + 1];
    return s;
}

static int c_max(void)
{
    int s = 0;
    /* near INT_MAX: hi = INT_MAX - 1 + 7, a range; the displacement
       -2147483600 fits 32 bits for chars only */
    for (int i = 2147483600; i < 2147483640; i += 7)
        s += carr[i - 2147483600] + iarr[i - 2147483600];
    return s;
}

static int c_over(void)
{
    int s = 0;
    /* the bound plus the step beyond INT_MAX: no range */
    for (int i = 2147483600; i < 2147483610; i += 40)
        s += carr[i - 2147483600] + carr[i - 2147483590];
    return s;
}

static int c_edge(void)
{
    int s = 0;
    /* hi + c at INT_MAX (folds) and one beyond (does not) */
    signed char *q = (signed char *)((unsigned long)carr - 2147483640UL);
    for (int i = 0; i < 7; i++)
        s += q[i + 2147483640];
    for (int i = 0; i < 8; i++)
        s += q[i + 2147483640];
    return s;
}

static int c_wide(void)
{
    int s = 0;
    for (int i = 0; i < 14; i++)        /* elements of 12 bytes: no scale */
        s += sarr12[i + 2].b - sarr12[i + 1].c;
    return s;
}

static int c_local(void)
{
    int s = 0;
    long loc[20];
    for (int i = 0; i < 20; i++)
        loc[i] = i * 3;
    for (int i = 0; i < 17; i += 2)     /* a local array */
        s += (int)(loc[i + 3] - loc[i]);
    return s;
}

/* with -fopt-leafregs and -fopt-inplace: a leaf (its parameters may keep
   the registers they arrive in), counters incremented in place by 32-bit
   adds, a long index updated in place */
static long c_leaf(const long *a, long x)
{
    long s = 0;
    for (int i = 0; i < 8; i++)
        s += a[i + 3] + a[x + 1];
    for (int j = 0; j < 20; j += 4)
        s ^= a[j + 2] - a[j];
    for (int k = 2; k <= 40; k += 2) {
        s += a[k - 2];
        x++;
        s -= a[x + 2];
    }
    return s;
}

static int counters(int n, int step)
{
    return c_range() + c_le() - c_neg() + c_body() + c_label() - c_case()
        + c_step(step) + c_bound(n) + c_after() + c_nested() - c_max()
        + c_over() + c_edge() + c_wide() + c_local() + (int)c_leaf(larr, 3);
}

/* the struct's address in a register variable */
static u64 blocks(struct blk *b, struct outer *o, const struct blk *cb,
                  volatile struct blk *vb)
{
    u64 s = 0;
    for (int i = 0; i < 32; i += 8) {
        b->a[i] += b->a[i + 1] ^ (b->a[i + 7] << 1);
        b->a[i + 3] = b->a[i + 2] * 3 + (*b).a[i + 4];
        s += b->a[i] + b->a[i + 3] + cb->a[i + 5];
    }
    for (int i = 0; i < 4; i++) {
        o->in.a[i + 2] = o->in.a[i] + o->s[i + 1] + o->m[i][3] + o->m[1][i];
        s += o->in.a[i + 2] + o->x;
    }
    s += b->a[ident(3)] + b->a[ident(4) + ident(1)];   /* calls in the index */
    s += b->a[2] + b->a[31] + b->pad;                   /* constants */
    s += b->a[(unsigned char)s % 32];
    for (int i = 0; i < 4; i++)
        s += vb->a[i + 1];                              /* volatile */
    {
        int (*pa)[4] = o->m;                            /* a pointer to arrays */
        for (int i = 0; i < 3; i++)
            s += (u64)pa[i][i + 1] + (*pa)[i];
    }
    return s;
}

/* the same index again, writes in between */
static long again(long *q, long x, long *alias)
{
    long s = q[x + 1] + q[x + 2] + q[x + 1];
    s += q[x + 1] * (q[x + 2] = 7) + q[x + 3];
    q[x + 1] = q[x + 2] + 1;
    *alias = 3;                 /* q[x + 3] through another pointer */
    s += q[x + 1] + q[x + 3];
    {
        volatile long vx = x;
        s += q[vx + 1] + q[vx + 2];
    }
    return s;
}

static long long_counter(void)
{
    long s = 0;
    for (long x = 0; x < 30; x++)
        s += larr[x] + larr[x + 2];
    for (unsigned long u = 0; u < 20; u += 3)
        s += larr[u + 1] - larr[u - 0];
    return s;
}

int main(void)
{
    struct outer o;
    struct blk b2;
    int i;
    long q[16];

    fill();
    longs(larr + 10, 4, (unsigned long)-3);
    printf("longs %lx\n", hash);
    ints(5, 0xffffffffu, INT_MAX - 40, INT_MIN + 3);
    printf("ints %lx\n", hash);
    printf("counters %d\n", counters(25, 3));
    memset(&o, 0, sizeof o);
    o.x = 9;
    for (i = 0; i < 32; i++)
        o.in.a[i] = i * 5, b2.a[i] = i ^ 0x55;
    for (i = 0; i < 8; i++)
        o.s[i] = (short)(i - 3);
    for (i = 0; i < 16; i++)
        o.m[i / 4][i % 4] = i * i;
    b2.pad = -7;
    printf("blocks %lx\n", blocks(&gblk, &o, &b2, &gblk));
    printf("blocks %lx\n", blocks(&b2, &o, &gblk, &b2));
    for (i = 0; i < 16; i++)
        q[i] = i * 11;
    printf("again %ld\n", again(q, 4, &q[7]));
    printf("long_counter %ld\n", long_counter());
    return 0;
}
