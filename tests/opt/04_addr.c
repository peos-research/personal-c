/* OPTI_ADDR (base + index * scale + offset as the address of a load or
   store, lea for pointer + integer, the same address used again), in the
   cases that break it: signed and unsigned indexes, negative ones, 32-bit
   indexes into 64-bit pointers (unsigned ones above 2^31), char, short,
   _Bool and long long indexes, constant indexes and large offsets,
   elements of every size, structs and fields, pointers to pointers,
   volatile elements, aliasing through other pointers, the same element
   twice in an expression with stores and calls in between, ++, --, op=,
   addresses taken, function pointers in arrays. The expected output is
   gcc's. */
#include <stdio.h>
#include <string.h>

struct px { unsigned char b, g, r, a; };
struct rec { short s; int i; long l; struct px p; char name[5]; };
struct wide { long q[3]; };

static long larr[64];
static int iarr[64];
static short sarr[64];
static signed char carr[64];
static unsigned char uarr[64];
static double darr[16];
static float farr[16];
static struct px pxs[16];
static struct rec recs[8];
static struct wide wides[4];
static int big[1 << 16];
static volatile int vol[8];

static unsigned long hash;
static void mix(unsigned long v) { hash = hash * 31 + v; }

static int twice(int x) { return x * 2; }
static int (*fns[2])(int) = { twice, twice };

static void fill(void)
{
    int i;
    for (i = 0; i < 64; i++) {
        larr[i] = i * 1000003L - 77;
        iarr[i] = i * 7919 - 300;
        sarr[i] = (short)(i * 517 - 9000);
        carr[i] = (signed char)(i * 13 - 100);
        uarr[i] = (unsigned char)(i * 29 + 3);
    }
    for (i = 0; i < 16; i++) {
        darr[i] = i * 1.25 - 3;
        farr[i] = i * 0.5f + 1;
        pxs[i].b = i, pxs[i].g = i * 2, pxs[i].r = i * 3, pxs[i].a = 255 - i;
    }
    for (i = 0; i < 8; i++) {
        recs[i].s = (short)(i - 4);
        recs[i].i = i * 100;
        recs[i].l = -i * 100000L;
        recs[i].p = pxs[i];
        memcpy(recs[i].name, "abcd", 5);
        recs[i].name[i % 4] = 'A' + i;
    }
    for (i = 0; i < (1 << 16); i++)
        big[i] = i ^ 0x5a5a;
}

/* every index type and sign, negative indexes through an offset pointer */
static void indexes(void)
{
    long *lp = larr + 32;
    int *ip = iarr + 32;
    short *sp = sarr + 32;
    signed char *cp = carr + 32;
    unsigned char *up = uarr + 32;
    int i;
    unsigned u;
    signed char sc;
    unsigned char uc;
    short sh;
    unsigned short us;
    long long ll;
    unsigned long long ull;
    _Bool b;

    for (i = -32; i < 32; i += 5)
        mix(lp[i] + ip[i] + sp[i] + cp[i] + up[i]);
    for (u = 0; u < 32; u += 3)
        mix(lp[u] - ip[u] + sp[u] - cp[u] + up[u]);
    /* 32-bit indexes made by truncating 64-bit values: the upper half of
       the register must not reach the address (zero- or sign-extended) */
    u = 3;
    mix(lp[u - 4 + 2]);            /* unsigned arithmetic wraps: lp[1] */
    ll = 0x100000005LL;
    mix(lp[(unsigned)ll] + ip[(unsigned)(ll * 3)] + sp[(int)ll]);
    ll = 0x7fffffff00000003LL;
    mix(lp[(int)ll] + cp[(unsigned short)(ll + 5)]);
    ll = 0xfffffffdLL;
    mix(lp[(int)ll] + ip[(int)ll - 1] + up[(signed char)ll]);   /* -3, -4, -3 */
    for (sc = -32; sc < 32; sc += 7)
        mix(lp[sc] * 3 + ip[sc] + sp[sc] + cp[sc] + up[sc]);
    for (uc = 0; uc < 32; uc += 6)
        mix(lp[uc] + ip[uc] - sp[uc]);
    for (sh = -30; sh < 30; sh += 11)
        mix(lp[sh] + cp[sh]);
    for (us = 0; us < 30; us += 4)
        mix(ip[us] + up[us]);
    for (ll = -31; ll < 31; ll += 9)
        mix(lp[ll] ^ ip[ll]);
    for (ull = 0; ull < 31; ull += 8)
        mix(lp[ull] + sp[ull]);
    b = 1;
    mix(lp[b] + ip[b] + lp[!b]);
    /* constant indexes, negative ones, large offsets */
    mix(lp[-32] + lp[31] + ip[-1] + sp[-2] + cp[-3] + up[-4] + lp[0] + ip[0]);
    mix(big[65535] + big[40000] + (&big[50000])[-10000] + (big + 30000)[20000]);
    {
        int *bp = big + 32768;
        mix(bp[-32768] + bp[32767] + bp[-20000] + bp[i - 32768 - 64 + 100]);
    }
}

/* elements of every size and kind, fields, structs */
static void kinds(void)
{
    int i, j = 3;
    double d = 0;
    float f = 0;
    for (i = 0; i < 16; i++) {
        d += darr[i] * darr[15 - i];
        f += farr[i] - farr[(i * 7) & 15];
        mix(pxs[i].r * 3 + pxs[i].g + pxs[15 - i].a - pxs[i].b);
    }
    mix((long)(d * 1000) + (long)(f * 1000));
    for (i = 0; i < 8; i++) {
        struct rec *r = &recs[i];
        mix(recs[i].s + recs[i].i + recs[i].l + recs[i].p.r + recs[i].name[j]);
        mix(r->s * r->i + r->l + r->p.g + r->name[i % 5]);
        mix(recs[7 - i].p.a + (&recs[i])->p.b + recs[i].name[i & 3]);
        recs[i].p.g += recs[(i + 1) & 7].p.r;
        recs[i].name[2] = recs[i].name[1] + 1;
        r->l -= recs[i].i;
    }
    for (i = 0; i < 8; i++)
        mix(recs[i].p.g + recs[i].name[2] + recs[i].l);
    for (i = 0; i < 4; i++) {
        wides[i].q[i % 3] = i * 11;
        wides[(i + 1) & 3] = wides[i];
    }
    for (i = 0; i < 4; i++)
        mix(wides[i].q[0] + wides[i].q[1] * 3 + wides[i].q[2] * 5);
}

/* pointers to pointers, arrays of arrays */
static void indirect(void)
{
    static int m[4][5];
    int *rows[4], **pp = rows;
    int i, j;
    for (i = 0; i < 4; i++) {
        rows[i] = m[i];
        for (j = 0; j < 5; j++)
            m[i][j] = i * 10 + j;
    }
    for (i = 0; i < 4; i++)
        for (j = 0; j < 5; j++) {
            pp[i][j] += m[3 - i][4 - j] * 2;
            mix(rows[i][j] + m[i][j] + (*(pp + i))[j]);
        }
    mix(fns[0](3) + fns[1](fns[0](4)));
}

/* the same element twice in an expression; stores, calls and aliases in
   between */
static int bump(int *p) { return ++*p; }

static void again(int *a, int *b, int n)
{
    int i, k = 0, k2 = 0;
    for (i = 0; i < n; i++) {
        a[i] = a[i] + b[i] * 3;
        a[i] = a[i] * a[i] - a[i];
        b[i] = (a[i] = 7, a[i] + 1);
        a[i] = bump(&k2) + a[i];
        a[i] = a[i] + bump(&k2) + b[i];
        a[i] += a[i] + b[i];
        a[i]++;
        --b[i];
        a[i] = a[i] > b[i] ? a[i] - b[i] : b[i] - a[i];
        k += a[i] * (b[i] + 1) - b[i];
        a[i] = (b[i] = 5, a[i] + b[i]);
        b[i] = b[i] * 2 + a[(i + 1) % n] + a[i] + b[i];
    }
    for (i = 0; i < n; i++)
        mix(a[i] * 7 + b[i] + k + k2);
}

/* addresses: &a[i], a + i, pointer differences */
static void addresses(void)
{
    int i;
    long *p;
    for (i = 0; i < 64; i += 9) {
        p = &larr[i];
        mix(p - larr + (&iarr[i] - iarr) + (int)(&sarr[i] - &sarr[0]));
        mix(*(larr + i) + *(iarr + i) + *(sarr + i) + *(carr + i));
        p = larr + i + 1;
        mix(p[-1] + *(p - 1));
        mix((char *)&recs[i & 7].p.g - (char *)recs);
    }
}

/* local arrays (the frame pointer as the base): addresses taken, elements
   passed to calls, ++ and op=, fields of small structs, the same element
   again, values saved around calls while their address is pending */
static long take(long *p, int v) { return *p * 3 + v; }

static void locals(int n)
{
    long w[16];
    unsigned x[16], k;
    int i;
    unsigned char c[16];
    struct px q[8];
    for (i = 0; i < 16; i++) {
        w[i] = i * i - 50;
        x[i] = i * 31 - 200u;
        c[i] = (unsigned char)(i * 37);
    }
    for (i = 0; i < 8; i++)
        q[i].r = i, q[i].g = i * 2, q[i].b = i * 3, q[i].a = 200 + i;
    for (i = 0, k = 0; i < n; i++) {
        w[i & 15] = take(&w[(i + 1) & 15], x[i & 15] & 0xffff) + (w[i & 15] & 0xffffffff);
        x[i & 15] += x[(i * 7) & 15] * c[i & 15];
        c[(i * 3) & 15]++;
        q[i & 7].g += q[(i + 3) & 7].r + c[i & 15];
        k += x[i & 15] - x[i & 15] * 2 + (unsigned)w[i & 15] + (unsigned)take(&w[i & 15], q[i & 7].a);
        x[i & 15] = x[i & 15] + x[(i + 1) & 15] + k;
    }
    for (i = 0; i < 16; i++)
        mix(w[i] + x[i] + c[i] + k);
    for (i = 0; i < 8; i++)
        mix(q[i].r + q[i].g * 3 + q[i].b + q[i].a);
}

/* volatile elements: every access stays */
static void volatiles(void)
{
    int i, s = 0;
    for (i = 0; i < 8; i++)
        vol[i] = i * 3;
    for (i = 0; i < 8; i++) {
        vol[i] += vol[(i + 1) & 7];
        s += vol[i] + vol[i];
    }
    mix(s);
}

int main(void)
{
    int a[6] = { 1, 2, 3, 4, 5, 6 }, b[6] = { 6, 5, 4, 3, 2, 1 };
    fill();
    indexes();
    printf("indexes %lu\n", hash);
    kinds();
    printf("kinds %lu\n", hash);
    indirect();
    printf("indirect %lu\n", hash);
    again(a, b, 6);
    printf("again %lu\n", hash);
    again(a, a, 6);
    printf("again2 %lu\n", hash);
    addresses();
    printf("addresses %lu\n", hash);
    volatiles();
    printf("volatiles %lu\n", hash);
    locals(40);
    printf("locals %lu\n", hash);
    return 0;
}
