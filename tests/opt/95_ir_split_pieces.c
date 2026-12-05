/* Frame bytes reached by accesses of more than one width (IR.24,
   -fopt-irsplit: ir_promote cuts them at every access's edges): a small
   struct built field by field and returned whole in registers, one passed
   in registers and read by fields, a union written as one type and read
   as another, bytes written one by one and read as a word, a field set on
   one way only, a double's halves; and what must keep its meaning: a
   field written after the whole was read, the struct's address taken,
   copies through memcpy of a size the pieces do not cut evenly. */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

struct len { float px, pct; u32 kind; };              /* 12 bytes: SSE then INTEGER */
struct pair { float a, b; };
struct mix { int i; short s, t; };
struct bytes { u8 a, b, c, d; u32 e; };

static u64 rs = 0x853c49e6748fea9bull;
static u32 rnd(void)
{
    rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17;
    return (u32)(rs >> 11);
}

static u32 fbits(float f)
{
    u32 u;
    memcpy(&u, &f, 4);
    return u;
}

static struct len mklen(float px, float pct, int kind)
{
    struct len r;
    memset(&r, 0, sizeof r);
    r.px = px;
    r.pct = pct;
    r.kind = (u8)kind;
    return r;
}

static float fin(float x)
{
    return x != x ? 0 : x > 1e30f ? 1e30f : x < -1e30f ? -1e30f : x;
}

/* built in a local, fields changed on some ways, returned whole */
static __attribute__((noinline)) struct len to_len(int k, float v)
{
    struct len r = mklen(0, 0, 1);
    if (k == 0)
        return r;
    if (k == 1) {
        r.kind = 4;
        return r;
    }
    if (k == 2) {
        r.pct = fin(v);
        if (r.pct == 0)
            r.pct = -0.0f;
    } else if (k == 3)
        r.px = fin(v * 2);
    else
        r = mklen(v, -v, k);
    return r;
}

/* passed by value, read by fields (static: copied in) */
static int lu(struct len l, int of)
{
    return (int)(l.px * 64) + (int)(l.pct * ((float)of / 64.0f) / 100.0f * 64);
}

static __attribute__((noinline)) int edges(const struct len *ls, int n, int of)
{
    int i, s = 0;
    for (i = 0; i < n; i++)
        s += ls[i].kind == 2 ? 0 : lu(ls[i], of);
    return s;
}

/* passed by value to a function not copied in */
static __attribute__((noinline)) u32 sum_len(struct len l)
{
    return fbits(l.px) * 3 + fbits(l.pct) * 5 + l.kind;
}

static __attribute__((noinline)) struct pair swap(struct pair p)
{
    struct pair q;
    q.a = p.b;
    q.b = p.a;
    return q;
}

/* a union: written as one type, read as another */
static __attribute__((noinline)) u64 pun(u32 x, u16 y, u16 z)
{
    union { u64 q; u32 w[2]; u16 h[4]; float f[2]; } u;
    u.w[0] = x;
    u.h[2] = y;
    u.h[3] = z;
    u64 a = u.q;
    u.f[1] = (float)x;
    return a ^ (u.q >> 7) ^ u.h[1];
}

/* bytes one by one, read as a word */
static __attribute__((noinline)) u64 bytes(u32 x)
{
    struct bytes b;
    u64 r;
    b.a = (u8)x;
    b.b = (u8)(x >> 8);
    b.c = (u8)(x >> 16);
    b.d = (u8)(x >> 24);
    b.e = x * 2654435761u;
    memcpy(&r, &b, 8);
    return r;
}

/* the whole read, then a field changed: a later read sees the change */
static __attribute__((noinline)) u64 rewrite(int i, short s)
{
    struct mix m;
    u64 a, b;
    m.i = i;
    m.s = s;
    m.t = (short)(s * 3);
    memcpy(&a, &m, 8);
    m.s = (short)(s + 1);
    memcpy(&b, &m, 8);
    return a * 31 + b;
}

/* a field set on one way only (the other's bytes as they were) */
static __attribute__((noinline)) u64 one_way(int c, u32 x)
{
    struct mix m;
    u64 r;
    m.i = (int)x;
    m.s = 7;
    m.t = 9;
    if (c)
        m.t = (short)x;
    memcpy(&r, &m, 8);
    return r;
}

/* a double's halves */
static __attribute__((noinline)) u32 halves(double d)
{
    union { double d; u32 w[2]; } u;
    u.d = d;
    return u.w[0] ^ (u.w[1] * 3);
}

/* a float stored whole, its address taken: memory stays */
static __attribute__((noinline)) void touch(struct len *l)
{
    l->pct += 1;
}

static __attribute__((noinline)) u32 escaped(float v)
{
    struct len r = mklen(v, v, 3);
    touch(&r);
    return fbits(r.px) ^ fbits(r.pct) ^ r.kind;
}

/* 12 bytes copied by memcpy over pieces of 4 */
static __attribute__((noinline)) u32 copy12(float a, float b, u32 k)
{
    struct len x = mklen(a, b, (int)k), y;
    memcpy(&y, &x, sizeof y);
    y.kind ^= 0x55;
    return fbits(y.px) + fbits(y.pct) * 7 + y.kind;
}

/* a global pair copied whole, its floats read (ir_narrow_loads: two loads
   where the copy was one; a symbol's address is its relocation's) */
static struct pair gp = { 3.5f, -1.25f };
struct node { struct node *next; int v; };
static struct node nodes[4] = { { &nodes[1], 1 }, { &nodes[2], 20 }, { &nodes[3], 300 }, { 0, 4000 } };
static struct node *ghead = &nodes[0];

static __attribute__((noinline)) u32 gsum(int k)
{
    struct pair q = gp;
    return fbits(q.a * (float)k + q.b);
}

/* objects of sibling scopes sharing frame bytes: a pointer walked in a
   loop, then two ints and a short (each shape its own variable) */
static __attribute__((noinline)) u64 scopes(int n)
{
    u64 r = 0;
    {
        struct node *s = ghead, **sp = &s;
        while (*sp) {
            r += (*sp)->v;
            *sp = (*sp)->next;
        }
    }
    {
        int a[2] = { n, n * 3 };
        short h = (short)(a[0] - a[1]);
        int *ap = a;
        r = r * 31 + (u64)(ap[0] + ap[1]) + (u64)(u16)h;
    }
    return r;
}

int main(void)
{
    struct len ls[8];
    u64 h = 0;
    int i, k;
    for (k = 0; k < 6; k++) {
        float v = (float)(int)(rnd() % 2000) / 8 - 100;
        struct len r = to_len(k, v);
        printf("to_len %d %08x %08x %u\n", k, fbits(r.px), fbits(r.pct), r.kind);
    }
    for (i = 0; i < 8; i++) {
        float px = (float)(int)(rnd() % 400) / 4, pct = (float)(int)(rnd() % 100);
        ls[i] = mklen(px, pct, (int)(rnd() % 3));
    }
    printf("edges %d %d\n", edges(ls, 8, 64 * 320), edges(ls, 8, 64 * 17));
    printf("sum_len %08x\n", sum_len(ls[3]));
    {
        struct pair p = { 1.5f, -2.25f }, q = swap(p);
        printf("swap %08x %08x\n", fbits(q.a), fbits(q.b));
    }
    for (i = 0; i < 64; i++) {
        u32 x = rnd(), y = rnd(), z = rnd(), w = rnd();
        h = h * 1099511628211ull ^ pun(x, (u16)y, (u16)z);
        h = h * 1099511628211ull ^ bytes(x);
        h = h * 1099511628211ull ^ rewrite((int)x, (short)w);
        h = h * 1099511628211ull ^ one_way((int)(x & 1), y);
        h = h * 1099511628211ull ^ halves((double)(int)x / 3.0);
        h = h * 1099511628211ull ^ escaped((float)(x % 1000));
        h = h * 1099511628211ull ^ copy12((float)(x % 77), (float)(x % 13), x);
    }
    printf("mixed %016llx\n", h);
    printf("gsum %08x %08x\n", gsum(3), gsum(-7));
    printf("scopes %llu %llu\n", scopes(5), scopes(-123456));
    return 0;
}
