/* The IR's loops and calls (PECC-IR.md section 11, "Everyday code"): a
   call the front says never returns ends its block (abort, exit, a
   function declared noreturn, in loops, taken and not); an inline
   expansion of a few scalars keeps its frame space (string_get's
   parameter and the saved c1 of QuickJS-ng's string_cmp, in one slot
   before); strength reduction of A + t, A - t and t - A with t a product
   made a counter (gfx_fill_triangle's edge functions), and of one whose
   product is read elsewhere too (it stays). The expected output is gcc's
   (-O0). */
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

__attribute__((noreturn, noinline)) static void fail(const char *what, int v)
{
    printf("fail %s %d\n", what, v);
    exit(3);
}

/* (a check that never fails in a loop: the failing block ends there) */
static long checked_sum(const int *a, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++) {
        if (a[i] < -1000)
            abort();
        if (a[i] > 1000)
            fail("big", a[i]);
        s += a[i];
    }
    return s;
}

/* (string_cmp's shape: a helper inlined twice in one comparison, the
   first result kept across the second) */
typedef struct str {
    uint32_t len : 31;
    uint32_t wide : 1;
    uint32_t hash;
    const void *chars;
} str;
static inline int get(const str *p, int i)
{
    return p->wide ? ((const uint16_t *)p->chars)[i] : ((const uint8_t *)p->chars)[i];
}
static int cmp(const str *a, const str *b, int xa, int xb, int len)
{
    int c1, c2;
    for (int i = 0; i < len; i++)
        if ((c1 = get(a, xa + i)) != (c2 = get(b, xb + i)))
            return c1 - c2;
    return 0;
}

/* (A - k * (i * 16 + 8), A + ..., ... - A over a row, 64 bits) */
static void edges(int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t py, int64_t x0, int64_t x1, int64_t out[4])
{
    int64_t s0 = 0, s1 = 0, s2 = 0, n = 0;
    for (int64_t i = x0; i < x1; i++) {
        int64_t px = i * 16 + 8;
        int64_t e0 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
        int64_t e1 = (by - ay) * (px - ax) + (bx + ay);
        int64_t e2 = (by - ay) * (px - bx) - (ax * 3);
        s0 += e0 >= 0, s1 ^= e1, s2 += e2 & 0xff;
        n++;
    }
    out[0] = s0, out[1] = s1, out[2] = s2, out[3] = n;
}

/* (the product read again: it stays a counter of its own) */
static int64_t twice_used(int64_t k, int64_t a, int64_t n)
{
    int64_t s = 0;
    for (int64_t i = 0; i < n; i++) {
        int64_t t = k * (i * 3 + 1);
        s += (a - t) ^ t;
    }
    return s;
}

int main(void)
{
    int a[40];
    for (int i = 0; i < 40; i++)
        a[i] = (i * 37) % 200 - 100;
    printf("%ld\n", checked_sum(a, 40));

    static const uint8_t n8[] = "hello, world";
    static const uint16_t n16[] = { 'h', 'e', 'l', 'l', 'o', ',', ' ', 'w', 'o', 'r', 'k', 0x263a };
    str s8 = { 12, 0, 1, n8 }, s16 = { 12, 1, 2, n16 };
    printf("%d %d %d %d\n", cmp(&s8, &s16, 0, 0, 12), cmp(&s8, &s16, 0, 0, 9), cmp(&s16, &s8, 2, 2, 10),
           cmp(&s8, &s8, 1, 1, 0));

    int64_t o[4];
    edges(16, 32, 400, 90, 72, -3, 31, o);
    printf("%lld %lld %lld %lld\n", (long long)o[0], (long long)o[1], (long long)o[2], (long long)o[3]);
    edges(-5000, 7, 12, -9000, 5, 10, 10, o);
    printf("%lld %lld %lld %lld\n", (long long)o[0], (long long)o[1], (long long)o[2], (long long)o[3]);
    edges(1 << 20, -3, 5, -(1 << 21), 1, 0, 50, o); /* (products near 2^42: no overflow) */
    printf("%lld %lld %lld %lld\n", (long long)o[0], (long long)o[1], (long long)o[2], (long long)o[3]);
    printf("%lld\n", (long long)twice_used(1234567, -99, 77));

    a[17] = 5000;
    checked_sum(a, 40); /* (fails: prints and exits 3) */
    printf("not reached\n");
    return 0;
}
