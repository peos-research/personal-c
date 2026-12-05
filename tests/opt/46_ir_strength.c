/* Strength reduction (PECC-IR.md IR.6, -fopt-irloops): a product of a
   value affine in a loop's counter and a value the loop does not change,
   carried from round to round as a sum: steps up and down, a counter that
   wraps, products that overflow, two edges back, an affine value of
   shifts, constants and subtractions, a constant factor, products whose
   factor changes in the loop (left alone), nested loops. Loads in a
   loop that writes no memory moved out of it; where the loop stores, or
   calls, they stay */
#include <stdio.h>
#include <stdint.h>

static uint32_t pix[4096];

/* gfx_fill_triangle's edge function, one row */
static uint64_t edges(int64_t x0, int64_t x1, int64_t ax, int64_t ay, int64_t bx, int64_t by, int64_t py)
{
    uint64_t h = 0;
    for (int64_t i = x0; i < x1; i++) {
        int64_t px = i * 16 + 8;
        int64_t e0 = (bx - ax) * (py - ay) - (by - ay) * (px - ax);
        int64_t e1 = (ax - bx) * (py - by) - (ay - by) * (px - bx);
        if (e0 > 0 || e1 < -100000)
            pix[i & 4095] = (uint32_t)i;
        h = h * 31 + (uint64_t)e0 + (uint64_t)e1 * 7;
    }
    return h;
}

static uint64_t down(int64_t n, int64_t k)
{
    uint64_t h = 0;
    for (int64_t i = n; i > -n; i -= 3)
        h ^= (uint64_t)((5 - 2 * i) * k) + h * 3;
    return h;
}

/* products that wrap past 64 bits */
static uint64_t wraps(int64_t k)
{
    uint64_t h = 0;
    for (int64_t i = INT64_MAX - 40; i < INT64_MAX - 2; i++)
        h += (uint64_t)(((uint64_t)i * 4 + 3) * (uint64_t)k) ^ (h >> 7);
    return h;
}

/* two edges back into the header (a continue) */
static uint64_t two_back(int64_t n, int64_t k)
{
    uint64_t h = 0;
    int64_t i = 0;
    while (i < n) {
        int64_t v = (i - 7) * k;
        i += 2;
        if (v & 4) {
            h += (uint64_t)v;
            continue;
        }
        h ^= (uint64_t)v * 3;
    }
    return h;
}

/* the factor changes in the loop: no reduction */
static uint64_t changing(int64_t n)
{
    uint64_t h = 0;
    int64_t k = 3;
    for (int64_t i = 0; i < n; i++) {
        h += (uint64_t)(i * k);
        k = k * 5 + 1;
    }
    return h;
}

/* a constant factor, not a power of two; nested loops */
static uint64_t nested(int64_t w, int64_t hgt, int64_t pitch)
{
    uint64_t h = 0;
    for (int64_t y = 0; y < hgt; y++)
        for (int64_t x = 0; x < w; x++)
            h = h * 7 + (uint64_t)(x * 12 + y * pitch) + (uint64_t)((x + y) * pitch);
    return h;
}

struct bound { int n; int pad[3]; };

static int bound_reads(const struct bound *s, const int *a)
{
    int t = 0;
    for (int i = 0; i < s->n; i++)
        t += a[i] * s->pad[1];
    return t;
}

/* the loop changes its own bound */
static int bound_stores(struct bound *s, int *a)
{
    int t = 0;
    for (int i = 0; i < s->n; i++) {
        t += a[i];
        if (i == 3)
            s->n = 9;
        a[i + 1] += 1;
    }
    return t;
}

static struct bound gb = { 20, { 1, 2, 3 } };
__attribute__((noinline)) static void shrink(void) { gb.n -= 2; }

/* a call changes it */
static int bound_calls(const int *a)
{
    int t = 0;
    for (int i = 0; i < gb.n; i++) {
        t += a[i];
        if (i == 2)
            shrink();
    }
    return t;
}

int main(void)
{
    volatile int64_t k = 1234567, p = 333, zero = 0;
    printf("edges %llx\n", (unsigned long long)edges(-5, 300, 100, 40, 2000, 900, 520));
    printf("edges %llx\n", (unsigned long long)edges(zero, zero, 1, 2, 3, 4, 5));
    printf("down %llx\n", (unsigned long long)down(100, k));
    printf("down %llx\n", (unsigned long long)down(zero, k));
    printf("wraps %llx\n", (unsigned long long)wraps(k * 0x1000001));
    printf("two_back %llx\n", (unsigned long long)two_back(99, k));
    printf("changing %llx\n", (unsigned long long)changing(50));
    printf("nested %llx\n", (unsigned long long)nested(37, 11, p));
    {
        static int a[64];
        struct bound b = { 30, { 4, 5, 6 } };
        for (int i = 0; i < 64; i++)
            a[i] = i * 3 - 7;
        int r1 = bound_reads(&b, a), r2, r3;
        r2 = bound_stores(&b, a);
        r3 = bound_calls(a);
        printf("bounds %d %d %d\n", r1, r2, r3);
    }
    uint64_t s = 0;
    for (int i = 0; i < 4096; i++)
        s += pix[i];
    printf("pix %llx\n", (unsigned long long)s);
    return 0;
}
