/* Frame objects sharing bytes (IR.22, x86_64-ir.c's xl_frame_compact):
   objects of blocks beside each other may take the same bytes, an object
   never shares with one of a block inside its own, and an object whose
   address escapes keeps its bytes for its whole block. Each case must give
   gcc's answers: blocks beside each other whose arrays and structs go to a
   function by address; an object whose address is kept in a global and
   read through it after blocks inside its own ran; an array whose address
   is kept across a loop whose body has arrays of its own; copies of an
   inlined function with an out parameter in blocks beside each other and
   one inside another; a switch whose cases' objects share; a recursion.
   The expected output is gcc's. */
#include <stdio.h>
#include <string.h>

struct big { int v[32]; };

static int *kept;           /* an escaped address, read later through it */
static unsigned long long sum;

__attribute__((noinline)) static void fill(int *p, int n, int seed)
{
    int i;
    for (i = 0; i < n; i++)
        p[i] = seed * 31 + i;
}

__attribute__((noinline)) static int total(const int *p, int n)
{
    int i, t = 0;
    for (i = 0; i < n; i++)
        t += p[i] * (i + 1);
    return t;
}

__attribute__((noinline)) static void keep(int *p)
{
    kept = p;
}

/* (reads the object kept, whatever ran since it was kept) */
__attribute__((noinline)) static int read_kept(int n)
{
    return total(kept, n);
}

/* blocks beside each other: their objects may share */
__attribute__((noinline)) static int siblings(int x)
{
    int r = 0;
    if (x & 1) {
        struct big a;
        fill(a.v, 32, x);
        r += total(a.v, 32);
    } else {
        struct big b;
        fill(b.v, 32, x + 1);
        r += total(b.v, 32);
    }
    {
        int c[40];
        fill(c, 40, x + 2);
        r += total(c, 40);
    }
    {
        char d[100];
        memset(d, x, sizeof d);
        d[(unsigned)x % 100u] = 7;
        r += d[3] + d[99] + d[(unsigned)x % 100u];
    }
    return r;
}

/* an escaped address: its object keeps its bytes for its whole block,
   blocks inside it running in between */
__attribute__((noinline)) static int escaped(int x)
{
    int r = 0;
    {
        struct big a;
        fill(a.v, 32, x);
        keep(a.v);
        {
            struct big b;
            fill(b.v, 32, x + 5);
            r += total(b.v, 32);
        }
        for (int i = 0; i < 3; i++) {
            int c[32];
            fill(c, 32, x + i);
            r += total(c, 32) & 0xff;
        }
        r += read_kept(32); /* (a, through the kept address) */
    }
    {
        struct big e;
        fill(e.v, 32, x + 9);
        r += total(e.v, 32);
    }
    return r;
}

/* an address kept across a loop whose body has arrays of its own */
__attribute__((noinline)) static int across_loop(int x)
{
    int acc[64], *p = acc;
    int i;
    memset(acc, 0, sizeof acc);
    for (i = 0; i < 20; i++) {
        int tmp[64];
        fill(tmp, 64, x + i);
        p[i & 63] += tmp[i & 63];
        p[(i * 7) & 63] ^= total(tmp, 8);
    }
    for (i = 0; i < 20; i++) {
        struct big t2;
        fill(t2.v, 32, i);
        p[i & 63] += t2.v[i & 31];
    }
    return total(acc, 64);
}

/* an inlined function with an out parameter (IR.18: its copy's frame below
   the caller's), copies beside each other and one inside another */
struct pair { int a, b, c[6]; };

static void get(int k, struct pair *out)
{
    int i;
    out->a = k * 3;
    out->b = k ^ 5;
    for (i = 0; i < 6; i++)
        out->c[i] = k + i;
}

static int use_pair(int k)
{
    struct pair p;
    get(k, &p);
    return p.a + p.b + total(p.c, 6);
}

static int nest_pair(int k)
{
    struct pair q;
    get(k + 1, &q);
    return use_pair(q.a) + q.c[5];
}

__attribute__((noinline)) static int copies(int x)
{
    int r = 0;
    char pad[300];
    memset(pad, 1, sizeof pad);
    if (x > 2) {
        r += use_pair(x);
    } else {
        r += use_pair(x + 1);
    }
    {
        r += nest_pair(x);
    }
    for (int i = 0; i < 4; i++) {
        r += use_pair(i + x);
    }
    return r + pad[(unsigned)x % 300u];
}

/* a switch whose cases' objects share */
__attribute__((noinline)) static int cases(int kind, int x)
{
    char big[400];
    memset(big, kind, sizeof big);
    switch (kind) {
    case 0: {
        struct big a;
        fill(a.v, 32, x);
        return total(a.v, 32) + big[1];
    }
    case 1: {
        int b[48];
        fill(b, 48, x);
        keep(b);
        return read_kept(48) + big[2];
    }
    case 2: {
        struct pair p;
        get(x, &p);
        return p.a + p.c[3] + big[3];
    }
    default: {
        int e[20], f[20];
        fill(e, 20, x);
        fill(f, 20, x + 1);
        e[x % 20] += f[(x + 3) % 20]; /* (indexes that may be negative as far as pecc knows) */
        return total(e, 20) - total(f, 20) + big[4];
    }
    }
}

/* a recursion through blocks with objects of their own */
__attribute__((noinline)) static int rec(int depth, int x)
{
    if (depth == 0)
        return x;
    if (x & 1) {
        int a[24];
        fill(a, 24, x);
        return rec(depth - 1, total(a, 24) & 0xffff) + a[3];
    } else {
        struct pair p;
        get(x, &p);
        return rec(depth - 1, (p.a + p.b) & 0xffff) + p.c[2];
    }
}

int main(void)
{
    int i;
    for (i = 0; i < 12; i++) {
        sum = sum * 1000003 + (unsigned)siblings(i);
        sum = sum * 1000003 + (unsigned)escaped(i);
        sum = sum * 1000003 + (unsigned)across_loop(i);
        sum = sum * 1000003 + (unsigned)copies(i);
        sum = sum * 1000003 + (unsigned)cases(i % 4, i);
        sum = sum * 1000003 + (unsigned)rec(i, i * 7);
    }
    printf("%llu %d %d %d\n", sum, escaped(3), across_loop(5), copies(1));
    return 0;
}
