/* -fopt-ir: the vectorizer's stores (d[i] = f(s[i], ...), one store a
   round, checked before the loop against each load's place: the same
   place, above, or whole rounds below vectorize; 1 to L - 1 elements
   below leave the loop to its scalar order), selects as blends, a push
   and pop the inliner left (ir_sp_pairs), a global function inlined, and
   64-bit values from 32-bit ones in pairs of registers */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

uint32_t over(uint32_t d, uint32_t s)
{
    uint32_t a = s >> 24;
    if (a == 255)
        return s;
    if (s == 0)
        return d;
    uint32_t k = 255 - a;
    uint32_t rb = ((d & 0xff00ffu) * k + 0x800080u) >> 8 & 0xff00ffu;
    uint32_t ag = ((d >> 8 & 0xff00ffu) * k + 0x800080u) & 0xff00ff00u;
    return s + (ag | rb);
}

static void __attribute__((noinline)) over_row(uint32_t *d, const uint32_t *s, size_t n)
{
    for (size_t i = 0; i < n; i++)
        d[i] = over(d[i], s[i]);
}

static void __attribute__((noinline)) shift_add(int32_t *d, const int32_t *s, int n, int32_t c)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i] + c;
}

static void __attribute__((noinline)) clampv(int32_t *d, const int32_t *a, const int32_t *b, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = a[i] < b[i] ? b[i] : a[i] > 100 ? 100 : a[i];
}

static void __attribute__((noinline)) widen(int64_t *d, const int32_t *s, long n, int64_t m)
{
    for (long i = 0; i < n; i++)
        d[i] = (int64_t)s[i] * 3 + m;
}

static uint64_t hash(const void *p, size_t n)
{
    const unsigned char *b = p;
    uint64_t h = 1469598103934665603ull;
    while (n--)
        h = (h ^ *b++) * 1099511628211ull;
    return h;
}

int main(void)
{
    static uint32_t px[300], sx[300];
    static int32_t buf[200];
    static int32_t a[77], b[77], c[77];
    static int64_t w[90];
    uint32_t st = 7;
    int i, k;
    for (i = 0; i < 300; i++) {
        st = st * 1103515245 + 12345;
        px[i] = st;
        st = st * 1103515245 + 12345;
        sx[i] = i % 8 == 0 ? st | 0xff000000u : i % 8 == 1 ? 0 : st;
    }
    over_row(px, sx, 300);
    over_row(px + 3, px + 3, 17);
    printf("%llx\n", (unsigned long long)hash(px, sizeof px));
    /* d = s + k elements: every distance from -12 to 12 */
    for (k = -12; k <= 12; k++) {
        for (i = 0; i < 200; i++)
            buf[i] = i * 7 - 300;
        shift_add(buf + 50, buf + 50 + k, 61, k);
        printf("%d:%llx ", k, (unsigned long long)hash(buf, sizeof buf));
    }
    printf("\n");
    for (i = 0; i < 77; i++)
        a[i] = i * 13 % 200 - 50, b[i] = i * 7 % 90;
    clampv(c, a, b, 77);
    clampv(a + 1, a, b, 70);
    printf("%llx %llx\n", (unsigned long long)hash(c, sizeof c), (unsigned long long)hash(a, sizeof a));
    widen(w, a, 77, -5);
    widen(w + 80, a, 5, 1LL << 40);
    printf("%llx\n", (unsigned long long)hash(w, sizeof w));
    return 0;
}
