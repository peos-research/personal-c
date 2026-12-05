/* OPTI_STACKSHARE: sibling blocks share frame space (peccgen.c, ss_begin;
  ). Each case fills what a sibling
   block, a loop's body or a later statement may be given and checks that
   what is still live kept its value. pecc, not upstream. */
#include <stdio.h>
#include <string.h>
#include <setjmp.h>
#include <stdlib.h>
#include <alloca.h>

static int sum(const unsigned char *p, int n)
{
    int s = 0;
    while (n--)
        s += *p++;
    return s;
}

static void fill(void *p, int c, int n)
{
    memset(p, c, n);
}

/* if/else branches and sequential blocks */
static int siblings(int x)
{
    int r = 0;
    if (x) {
        unsigned char a[300];
        fill(a, 1, sizeof a);
        r += sum(a, sizeof a);
    } else {
        unsigned char b[300];
        fill(b, 2, sizeof b);
        r += sum(b, sizeof b);
    }
    {
        unsigned char c[200];
        fill(c, 3, sizeof c);
        {
            unsigned char d[100];
            fill(d, 4, sizeof d);
            r += sum(d, sizeof d);
        }
        {
            unsigned char e[100];
            fill(e, 5, sizeof e);
            r += sum(e, sizeof e);
        }
        r += sum(c, sizeof c); /* c is still 3s */
    }
    return r;
}

/* a pointer to an outer block's array, used after inner blocks */
static void escape(void)
{
    char a[16];
    char *p = a;
    strcpy(a, "hello");
    {
        char b[64];
        fill(b, 'x', sizeof b);
        b[63] = 0;
        p[0] = b[0] == 'x' ? 'H' : '?';
    }
    {
        char c[64];
        fill(c, 'y', sizeof c);
        (void)c;
    }
    printf("escape: %s\n", p);
}

/* compound literals in a loop's condition live for the whole loop: they
   must not share the body's space (the loop tested at the bottom parses
   them after the body) */
static int cond_literal_for(void)
{
    int *p = 0, s = 0, i;
    for (i = 0; i < 3 && (p = (i == 0 ? (int[]){ 10, 20 } : p)); i++) {
        unsigned char big[64];
        fill(big, 0x55, sizeof big);
        s += p[0] + p[1] + big[i];
    }
    return s;
}

static int cond_literal_while(void)
{
    int *p = 0, s = 0, i = 0;
    while (i < 3 && (p = (p ? p : (int[]){ 7, 8 }))) {
        unsigned char big[64];
        fill(big, 0x11, sizeof big);
        s += p[0] * p[1] + big[i];
        i++;
    }
    return s;
}

static int cond_literal_do(void)
{
    int *p = 0, s = 0, i = 0;
    do {
        unsigned char big[64];
        fill(big, 0x22, sizeof big);
        s += big[1] + (p ? p[0] + p[1] : 0);
    } while (++i < 4 && (p = (p ? p : (int[]){ 3, 4 })));
    return s;
}

/* a loop's increment with a statement expression, the body's blocks */
static int loop_blocks(int n)
{
    int s = 0, i;
    for (i = 0; i < n; i += ({ int k[4] = { 1, 1, 1, 1 }; k[i & 3]; })) {
        {
            int a[32];
            for (int j = 0; j < 32; j++)
                a[j] = i + j;
            s += a[31];
        }
        if (i & 1) {
            int b[32];
            for (int j = 0; j < 32; j++)
                b[j] = -j;
            s += b[31];
            continue;
        } else {
            int c[32];
            for (int j = 0; j < 32; j++)
                c[j] = 2 * j;
            s += c[31];
            if (i == 5)
                break;
        }
    }
    return s;
}

struct big { int v[16]; };

static struct big mk(int x)
{
    struct big b;
    for (int i = 0; i < 16; i++)
        b.v[i] = x + i;
    return b;
}

static int add3(int a, int b, int c)
{
    return a * 100 + b * 10 + c;
}

/* statement expressions: their value may be one of their objects; a block
   inside one, a pending operand while one runs */
static int stmt_expr(int c)
{
    int x = 3, r;
    r = add3(({ struct big s = mk(1); { char z[64]; fill(z, 9, 64); } s; }).v[2],
             ({ struct big t = mk(4); if (c) { char z[64]; fill(z, 8, 64); } t; }).v[1],
             x * 2 + ({ int z = 1; if (c) { unsigned char q[100]; fill(q, 1, 100); z += sum(q, 3); } z; }));
    r += ({ int y = x; { int big[40]; for (int i = 0; i < 40; i++) big[i] = i; y += big[39]; } y; });
    return r;
}

/* a pending operand (a * b, in a register) saved by a call in a block
   inside a statement expression: its temporary outlives the block */
static int pending(int c, int a, int b)
{
    return a * b + ({ if (c) { unsigned char q[64]; fill(q, 1, 64); c = sum(q, 64); }
                      int z[16]; fill(z, 0, sizeof z); z[0] + c; });
}

/* a statement expression's value is one of its objects (pecc keeps it as an
   lvalue there) while the next one runs */
static int stmt_expr_value(int k)
{
    int r = ({ struct big s = mk(k); s; }).v[0] + ({ struct big t = mk(2 * k); t; }).v[0];
    return r;
}

/* goto into and out of blocks, labels in loops */
static int gotos(int n)
{
    int s = 0, i = 0;
again:
    {
        int a[8];
        for (int j = 0; j < 8; j++)
            a[j] = i;
        s += a[7];
        if (++i < n)
            goto again;
    }
    {
        int b[8];
        fill(b, 0, sizeof b);
        i = 0;
    in:
        b[i & 7] += 1;
        if (++i < 10)
            goto in;
        s += b[0] + b[1];
    }
    if (n > 100)
        goto in2;
    {
        int c[8];
        fill(c, 0, sizeof c);
        c[0] = 5;
    in2:
        s += 1;
    }
    return s;
}

/* case labels in blocks, Duff's device */
static int cases(int x)
{
    int r = 0;
    switch (x) {
    case 0: {
        int a[16];
        for (int i = 0; i < 16; i++)
            a[i] = i;
        r = a[15];
        break;
    }
    case 1: {
        int b[16];
        for (int i = 0; i < 16; i++)
            b[i] = 2 * i;
        r = b[15];
    }
    /* fall through */
    case 2: {
        int c[16];
        for (int i = 0; i < 16; i++)
            c[i] = 3 * i;
        r += c[15];
        break;
    }
    default:
        r = -1;
    }
    return r;
}

static int duff(int count)
{
    unsigned char from[40], to[40];
    unsigned char *f = from, *t = to;
    int n = (count + 3) / 4;
    for (int i = 0; i < 40; i++)
        from[i] = i, to[i] = 0;
    switch (count % 4) {
    case 0: do { { char pad[32]; fill(pad, 0, 32); } *t++ = *f++;
    case 3:      *t++ = *f++;
    case 2:      *t++ = *f++;
    case 1:      *t++ = *f++;
            } while (--n > 0);
    }
    return sum(to, 40);
}

/* setjmp in a block, longjmp from a later one */
static jmp_buf jb;

static void jump(void)
{
    longjmp(jb, 1);
}

static int sj(void)
{
    {
        volatile int x = 5;
        char keep[32];
        fill(keep, 1, 32);
        if (setjmp(jb))
            return x + keep[0];
    }
    {
        char big[64];
        fill(big, 0x7f, sizeof big);
        jump();
    }
    return 0;
}

/* variable length arrays and alloca in blocks */
static int vla(int n)
{
    int s = 0;
    {
        int v[n];
        for (int i = 0; i < n; i++)
            v[i] = i;
        {
            int w[16];
            for (int i = 0; i < 16; i++)
                w[i] = 100;
            s += w[3];
        }
        s += v[n - 1];
    }
    {
        int u[32];
        for (int i = 0; i < 32; i++)
            u[i] = 1;
        s += u[31];
    }
    {
        char *a = alloca(n * 4);
        fill(a, 2, n * 4);
        {
            char z[40];
            fill(z, 3, 40);
            s += z[0];
        }
        s += a[n * 4 - 1];
    }
    return s;
}

/* cleanups run when a block is left, before a sibling reuses its space */
static int cleaned;

static void done(int *p)
{
    cleaned += *p;
}

static int cleanup(int n)
{
    for (int i = 0; i < n; i++) {
        {
            int a __attribute__((cleanup(done))) = 10 + i;
            char pad[32];
            fill(pad, 0, 32);
            if (i == 1)
                continue;
            if (i == 3)
                break;
        }
        {
            int b __attribute__((cleanup(done))) = 100;
            char pad[32];
            fill(pad, 0x7f, 32);
        }
    }
    return cleaned;
}

/* structs returned by value, temporaries saved across calls, in sibling
   blocks */
static int temps(int k)
{
    int s = 0;
    {
        struct big a = mk(k);
        s += a.v[3] + mk(k + 1).v[4] * mk(k + 2).v[5];
    }
    {
        long l = (long)k * 1000;
        s += (int)(l / 7 + mk(k).v[0] * (l % 9 + mk(3).v[1]));
    }
    if (k) {
        struct big b = mk(-k);
        s += b.v[15];
    } else {
        struct big c = mk(k);
        s += c.v[0];
    }
    return s;
}

/* a register saved across a call goes to a temporary that pecc reuses: one
   made in a block is not reused over a sibling's array */
static int sq(int a)
{
    return a * a;
}

static long tsum(long *p)
{
    return p[0] + p[1] + p[2] + p[3];
}

static int temp_reuse(int a, int b)
{
    int s = 0;
    {
        int k = a * b + sq(a);
        s += k;
    }
    {
        long arr[4] = { 1, 2, 3, 4 };
        s += a * b + (int)tsum(arr);
    }
    return s;
}

/* deep nesting: each level's array live while the inner ones run */
static int nest(int d)
{
    int s = 0;
    {
        int a[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
        {
            int b[8] = { 10, 20, 30, 40, 50, 60, 70, 80 };
            {
                int c[8];
                fill(c, 0, sizeof c);
                s += c[0] + b[d] + a[d];
            }
            {
                int e[8];
                fill(e, 0xff, sizeof e);
                s += e[0] + b[d + 1];
            }
            s += b[7] + a[7];
        }
        {
            int f[16];
            fill(f, 0, sizeof f);
            s += f[3] + a[0];
        }
    }
    return s;
}

int main(void)
{
    printf("siblings: %d %d\n", siblings(0), siblings(1));
    escape();
    printf("cond literals: %d %d %d\n", cond_literal_for(), cond_literal_while(),
           cond_literal_do());
    printf("loop blocks: %d %d\n", loop_blocks(4), loop_blocks(9));
    printf("stmt expr: %d %d %d\n", stmt_expr(0), stmt_expr(1), stmt_expr_value(1));
    printf("pending: %d %d\n", pending(0, 6, 7), pending(1, 6, 7));
    printf("gotos: %d %d\n", gotos(1), gotos(4));
    printf("cases: %d %d %d %d\n", cases(0), cases(1), cases(2), cases(3));
    printf("duff: %d %d %d\n", duff(7), duff(8), duff(13));
    printf("setjmp: %d\n", sj());
    printf("vla: %d %d\n", vla(3), vla(20));
    printf("cleanup: %d\n", cleanup(5));
    printf("temps: %d %d %d\n", temps(0), temps(5), temp_reuse(6, 7));
    printf("nest: %d %d\n", nest(0), nest(3));
    return 0;
}
