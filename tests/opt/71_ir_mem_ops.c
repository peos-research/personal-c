/* A load, an add, sub, and, or or xor on it and the store of the result to
   the same place: one instruction on the memory (add $1, m; or %r, m), at
   every width, with an immediate (a byte's, a word's, 32 bits) or a
   register, through a pointer, an index, a global and the frame; the
   result read again (not fused), sub's operand the load's second (not
   fused), the store elsewhere (not fused). The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

struct obj { int32_t ref; uint8_t flags; int16_t s; int64_t n; uint32_t u; };
static struct obj g = { 5, 0x81, -7, 1LL << 40, 0xfffffff0u };
static int64_t garr[8];

__attribute__((noinline)) static void dup(struct obj *p) { p->ref++; }
__attribute__((noinline)) static void undup(struct obj *p) { p->ref--; }
__attribute__((noinline)) static int unref(struct obj *p) { return --p->ref <= 0; }
__attribute__((noinline)) static void flags(struct obj *p, int k)
{
    p->flags |= 4;
    p->flags &= ~1;
    p->flags ^= (uint8_t)k;
}
__attribute__((noinline)) static void halves(struct obj *p, int k)
{
    p->s -= 3;
    p->s += (int16_t)k;
    p->s ^= 0x1234;
    p->s |= (int16_t)0x8000;
}
__attribute__((noinline)) static void wide(struct obj *p, int64_t k)
{
    p->n += k;
    p->n -= 0x7fffffff;
    p->n ^= (int64_t)1 << 62;
    p->n &= ~(int64_t)0xff;
    p->n += 100000;
    p->u += 0x80000000u;
    p->u |= (uint32_t)k;
}
__attribute__((noinline)) static void idx(int64_t *a, int i, int64_t v)
{
    a[i] ^= v;
    a[i + 1] += 7;
    a[i * 2 % 7] -= v;
}
__attribute__((noinline)) static int64_t keep(int32_t *p)
{
    int32_t v = *p + 5;
    *p = v;
    return v * 3;
}
__attribute__((noinline)) static int32_t rsub(int32_t *p, int32_t k)
{
    *p = k - *p;
    return *p;
}
__attribute__((noinline)) static void elsewhere(int32_t *p, int32_t *q) { *q = *p + 9; }
__attribute__((noinline)) static int frame(int k)
{
    volatile int sink;
    int a[4] = { k, k + 1, k + 2, k + 3 };
    int *p = a + (k & 3);
    *p += 11;
    *p ^= k;
    sink = a[0] + a[1] + a[2] + a[3];
    return sink;
}
/* many values live: the operand in a slot, the address's base too */
__attribute__((noinline)) static uint64_t pressure(const int64_t *a, uint64_t *b, int n)
{
    uint64_t x0 = a[0], x1 = a[1], x2 = a[2], x3 = a[3], x4 = a[4], x5 = a[5], x6 = a[6], x7 = a[7];
    for (int i = 0; i < n; i++) {
        b[i & 7] += x0 * (uint64_t)i;
        b[(i + 3) & 7] ^= x1 + x2;
        b[(i + 5) & 7] -= x3 - x4;
        b[i & 3] |= x5 & x6;
        x0 += x7, x1 ^= x0, x2 += x1, x3 -= x2, x4 ^= x3, x5 += x4, x6 -= x5, x7 ^= x6;
    }
    return x0 + x1 + x2 + x3 + x4 + x5 + x6 + x7;
}

int main(void)
{
    struct obj o = { 1, 0x10, 100, -5, 7 };
    int32_t w = 40, z = 0;
    int64_t a[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    uint64_t b[8] = { 0 };
    int i, r;
    dup(&o), dup(&o), undup(&o);
    r = unref(&o);
    printf("ref %d %d\n", o.ref, r);
    r = unref(&o);
    printf("ref %d %d\n", o.ref, r);
    for (i = 0; i < 5; i++)
        flags(&o, i * 37), flags(&g, i + 200), halves(&o, i * 1000), halves(&g, -i);
    printf("flags %u %u halves %d %d\n", o.flags, g.flags, o.s, g.s);
    for (i = 0; i < 4; i++)
        wide(&o, i * 0x123456789LL), wide(&g, -i);
    printf("wide %lld %u %lld %u\n", (long long)o.n, o.u, (long long)g.n, g.u);
    for (i = 0; i < 6; i++)
        idx(a, i, i * 0x10001), idx(garr, i, -i);
    for (i = 0; i < 8; i++)
        printf("%lld %lld ", (long long)a[i], (long long)garr[i]);
    printf("\n");
    {
        int64_t k = keep(&w);
        printf("keep %lld %d\n", (long long)k, w);
        r = rsub(&w, 3);
        printf("rsub %d %d\n", r, w);
    }
    elsewhere(&w, &z);
    printf("elsewhere %d %d\n", w, z);
    printf("frame %d %d\n", frame(5), frame(-3));
    printf("pressure %llu", (unsigned long long)pressure(a, b, 50));
    for (i = 0; i < 8; i++)
        printf(" %llu", (unsigned long long)b[i]);
    printf("\n");
    return 0;
}
