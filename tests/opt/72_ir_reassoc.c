/* Sums of constants joined: (x + c1) + c2, (x - c1) + c2, (c1 + x) - c2,
   at 32 and 64 bits (unsigned ones wrapping past UINT_MAX, signed ones
   near INT_MIN and INT_MAX), the first sum read elsewhere too; an address plus a constant (a
   member of a member, an array in a struct, a global's element) one
   address; a frame object's address plus a constant left as it was. The
   expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

struct in { int64_t pad[3]; struct { int32_t a, b; } list[10]; };
struct out { int32_t head; struct in in[3]; };
static struct out g;
static char tab[64];

__attribute__((noinline)) static uint64_t round8(uint64_t size) { return ((size + 8 - 1) & ~(uint64_t)7) + 8; }
__attribute__((noinline)) static int32_t sub2(int32_t x) { return (x - 3) - 4; }
__attribute__((noinline)) static int32_t mix(int32_t x) { return (5 + x) - 9; }
__attribute__((noinline)) static uint32_t umix(uint32_t x) { return (x - 0xfffffff0u) + 0x20u; }
__attribute__((noinline)) static int64_t both(int64_t x, int64_t *other)
{
    int64_t y = x + 1000;
    *other = (int64_t)((uint64_t)y * 3);
    return y - 999;
}
__attribute__((noinline)) static int32_t *member(struct out *o, int i, int j) { return &o->in[i].list[j].b; }
__attribute__((noinline)) static char *gtab(int i) { char *p = tab + 4; return p + 10 + i; }
__attribute__((noinline)) static int frame(int k)
{
    int a[8], *p;
    for (int i = 0; i < 8; i++)
        a[i] = i * k;
    p = a + 2;
    p = p + 3;
    return *p + p[-4];
}

int main(void)
{
    int64_t other;
    int i;
    uint64_t sizes[] = { 0, 1, 7, 8, 9, 15, 16, 0xfffffffffffffff8ull, 0xffffffffffffffffull };
    int32_t xs[] = { 0, 7, -7, 2147483640, -2147483641, 1000, -1000 };
    for (i = 0; i < 9; i++)
        printf("%llu ", (unsigned long long)round8(sizes[i]));
    printf("\n");
    for (i = 0; i < 7; i++)
        printf("%d %d %u | ", sub2(xs[i]), mix(xs[i]), umix((uint32_t)xs[i]));
    printf("\n");
    printf("both %lld ", (long long)both(5, &other));
    printf("%lld ", (long long)other);
    printf("%lld\n", (long long)both(-9223372036854775807LL + 500, &other));
    for (i = 0; i < 3; i++)
        *member(&g, i, i * 3) = i + 40;
    printf("member %d %d %d %ld\n", g.in[0].list[0].b, g.in[1].list[3].b, g.in[2].list[6].b,
           (long)((char *)member(&g, 2, 9) - (char *)&g));
    *gtab(5) = 'x';
    printf("gtab %c %ld\n", tab[19], (long)(gtab(-14) - tab));
    printf("frame %d %d\n", frame(3), frame(-11));
    return 0;
}
