/* Blocks laid out without a profile (PECC-OPTIMIZER.md "irguess",
   "irorder", "irret", "irwrap"): early returns of a constant (guessed
   unlikely, their moves split off and laid out last), a hinted way that
   moves values, returns copied in place of a jump to a shared one, and
   the entry's test before the frame (its parameters read where they came
   in: rdi, rsi, rdx, rcx, r8, r9, moved to callee-saved registers after
   the frame). Each result checked against the same work done plainly */
#include <stdio.h>
#include <stdint.h>

#define unlikely(x) __builtin_expect(!!(x), 0)

static volatile int64_t sink;

__attribute__((noinline)) static int64_t use(int64_t a)
{
    sink = a;
    return a * 5 + 1;
}

struct node { struct node *next; int64_t v; };

/* the entry's test on rdi; k, m, n, o, p kept across calls (callee-saved) */
__attribute__((noinline)) static int64_t walk(struct node *nd, int64_t k, int64_t m, int64_t n, int64_t o, int64_t p)
{
    int64_t s = 0;
    if (!nd)
        return -1;
    for (; nd; nd = nd->next)
        s += use(nd->v * k + m) ^ n ^ (o - p);
    return s + k + n;
}

/* the entry's test on the fourth argument (rcx) */
__attribute__((noinline)) static int64_t fourth(int64_t a, int64_t b, int64_t c, int64_t d)
{
    if (d == 7)
        return 0;
    return use(a) + use(b) * c + d;
}

/* hinted: the unlikely way moves a value to the shared return */
__attribute__((noinline)) static int64_t hinted(int64_t a, int64_t b)
{
    int64_t r;
    if (unlikely(a < 0))
        return b;
    r = use(a);
    if (unlikely(r == 6))
        return 0;
    if (r & 1)
        r = use(r + b);
    return r;
}

/* void's early returns */
__attribute__((noinline)) static void store(int64_t *p, int64_t v)
{
    if (!p)
        return;
    if (v < 0)
        return;
    *p = use(v);
}

/* several early returns, then a loop */
__attribute__((noinline)) static int classify(const char *s)
{
    int n = 0;
    if (!s)
        return -2;
    if (!*s)
        return -1;
    if (*s == '#')
        return 0;
    while (*s)
        n += *s++ == 'a';
    return n;
}

static int64_t walk_plain(struct node *nd, int64_t k, int64_t m, int64_t n, int64_t o, int64_t p)
{
    volatile int64_t s = 0;
    if (!nd)
        return -1;
    for (; nd; nd = nd->next)
        s = s + (((nd->v * k + m) * 5 + 1) ^ n ^ (o - p));
    return s + k + n;
}

int main(void)
{
    struct node ns[16];
    int64_t x = 3, y = 0;
    int bad = 0, i;
    for (i = 0; i < 16; i++)
        ns[i].v = i * 37 - 100, ns[i].next = i < 15 ? &ns[i + 1] : NULL;
    for (i = 0; i < 16; i++) {
        if (walk(&ns[i], i, 3 - i, i * 7, 11, i) != walk_plain(&ns[i], i, 3 - i, i * 7, 11, i))
            bad++, printf("walk %d\n", i);
    }
    if (walk(NULL, 1, 2, 3, 4, 5) != -1)
        bad++, printf("walk NULL\n");
    if (fourth(1, 2, 3, 7) != 0 || fourth(1, 2, 3, 4) != 6 + 11 * 3 + 4)
        bad++, printf("fourth\n");
    if (hinted(-3, 9) != 9 || hinted(1, 0) != 0)
        bad++, printf("hinted 1\n");
    if (hinted(2, 4) != 76)
        bad++, printf("hinted 2: %lld\n", (long long)hinted(2, 4));
    store(NULL, 3);
    store(&y, -1);
    if (y != 0)
        bad++, printf("store 1\n");
    store(&y, x);
    if (y != 16)
        bad++, printf("store 2\n");
    if (classify(NULL) != -2 || classify("") != -1 || classify("#a") != 0 || classify("banana") != 3)
        bad++, printf("classify\n");
    printf(bad ? "layout: %d wrong\n" : "layout: ok\n", bad);
    return 0;
}
