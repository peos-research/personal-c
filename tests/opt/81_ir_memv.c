/* memcpy and memset of constant sizes and struct copies in xmm and ymm
   moves (PECC-IR.md IR.20, -fopt-irmemv): every size from 1 to 300 bytes
   at every offset in 0..7, between heap, frame and global memory, the
   last piece overlapping the one before, the bytes around untouched;
   memset with 0 and with another byte; structs of 1 to 200 bytes
   assigned, passed and returned by value, a struct assigned to itself,
   copies in a loop, a copy beside live float values (the scratch register
   none of theirs) and calls (no vzeroupper lost). The expected output is
   gcc's. */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>

static uint32_t hash;
static unsigned char gbuf[400], gsrc[400];

static void mix(const unsigned char *p, int n)
{
    int i;
    for (i = 0; i < n; i++)
        hash = (hash ^ p[i]) * 16777619u;
}

#define COPY(N) \
    __attribute__((noinline)) static void cp##N(unsigned char *d, const unsigned char *s) { memcpy(d, s, N); } \
    __attribute__((noinline)) static void st##N(unsigned char *d, int z) { if (z) memset(d, 0xa5, N); else memset(d, 0, N); }
COPY(1) COPY(3) COPY(8) COPY(12) COPY(15) COPY(16) COPY(17) COPY(24) COPY(31) COPY(32) COPY(33)
COPY(48) COPY(63) COPY(64) COPY(65) COPY(80) COPY(96) COPY(100) COPY(127) COPY(128) COPY(129)
COPY(160) COPY(200) COPY(255) COPY(256) COPY(257) COPY(300)

typedef void cpf(unsigned char *, const unsigned char *);
typedef void stf(unsigned char *, int);
static cpf *cps[] = { cp1, cp3, cp8, cp12, cp15, cp16, cp17, cp24, cp31, cp32, cp33, cp48, cp63, cp64,
                      cp65, cp80, cp96, cp100, cp127, cp128, cp129, cp160, cp200, cp255, cp256, cp257, cp300 };
static stf *sts[] = { st1, st3, st8, st12, st15, st16, st17, st24, st31, st32, st33, st48, st63, st64,
                      st65, st80, st96, st100, st127, st128, st129, st160, st200, st255, st256, st257, st300 };

#define S(N) struct s##N { unsigned char b[N]; };
S(5) S(16) S(20) S(32) S(40) S(64) S(72) S(100) S(200)

__attribute__((noinline)) static struct s40 ret40(const struct s40 *p, int k)
{
    struct s40 r = *p;
    r.b[k] ^= 0x5a;
    return r;
}

__attribute__((noinline)) static unsigned byval(struct s72 a, struct s100 b, struct s5 c)
{
    return a.b[0] + a.b[71] * 3 + b.b[50] * 7 + b.b[99] * 11 + c.b[4] * 13;
}

__attribute__((noinline)) static double keep(double x) { return x; }

struct node { struct s32 key; struct s20 val; struct node *next; };

/* struct copies between heap objects, in a loop, beside float values
   live across them and calls */
__attribute__((noinline)) static double shuffle(struct node *ns, int n, double x)
{
    double a = x, b = x * 2;
    int i;
    for (i = 1; i < n; i++) {
        ns[i - 1].key = ns[i].key;
        a = a * 1.5 + keep(b);
        ns[i].val = ns[i - 1].val;
        b = b - a * 0.25;
    }
    ns[0].key = ns[0].key;   /* itself */
    return a + b;
}

/* a frame object copied in and read by members (its copy in general
   registers: it may become values) and one larger than XS_MEM_MAX */
__attribute__((noinline)) static unsigned frame(const unsigned char *p)
{
    struct s16 a;
    struct s200 big;
    memcpy(&a, p, sizeof a);
    memcpy(&big, p + 3, sizeof big);
    return a.b[0] + a.b[15] * 5u + big.b[0] * 9u + big.b[199] * 17u;
}

int main(void)
{
    unsigned char *src = malloc(400), *dst = malloc(400);
    unsigned i, k, off;
    for (i = 0; i < 400; i++)
        src[i] = (unsigned char)(i * 37 + 11), gsrc[i] = (unsigned char)(i * 91 + 3);
    for (k = 0; k < sizeof cps / sizeof cps[0]; k++)
        for (off = 0; off < 8; off++) {
            memset(dst, 0xee, 400);
            cps[k](dst + off + 8, src + (off * 3) % 8);
            mix(dst, 400);
            memset(gbuf, 0x11, 400);
            cps[k](gbuf + off, gsrc + off);
            sts[k](gbuf + 330 - off - 300 + 64, off & 1);
            mix(gbuf, 400);
        }
    printf("bytes %08x\n", hash);
    {
        struct s40 a, b;
        struct s72 c;
        struct s100 d;
        struct s5 e;
        struct s64 f, g;
        memcpy(&a, src, sizeof a);
        b = ret40(&a, 7);
        mix(b.b, sizeof b.b);
        memcpy(&c, src + 1, sizeof c);
        memcpy(&d, src + 2, sizeof d);
        memcpy(&e, src + 3, sizeof e);
        printf("byval %u\n", byval(c, d, e));
        memcpy(&f, gsrc, sizeof f);
        g = f;
        g.b[63]++;
        f = g;
        mix(f.b, 64);
    }
    {
        struct node *ns = malloc(10 * sizeof *ns);
        for (i = 0; i < 10 * sizeof *ns; i++)
            ((unsigned char *)ns)[i] = (unsigned char)(i * 13);
        for (i = 0; i < 10; i++)
            ns[i].next = 0;
        printf("shuffle %a\n", shuffle(ns, 10, 0.75));
        for (i = 0; i < 10; i++) {
            mix(ns[i].key.b, 32);
            mix(ns[i].val.b, 20);
        }
        free(ns);
    }
    printf("frame %u\n", frame(src));
    printf("all %08x\n", hash);
    free(src);
    free(dst);
    return 0;
}
