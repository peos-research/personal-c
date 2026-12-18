/* __builtin_prefetch(addr[, rw[, locality]]): one, two and three
   arguments, each locality and both hints (x86_64: prefetchnta, t2, t1,
   t0 by the locality, code.rc), the address evaluated once and nothing
   else done, addresses past an array's end and 0 (a hint never faults),
   in a loop, __has_builtin. The expected output is gcc's. */
#include <stdio.h>

#if __has_builtin(__builtin_prefetch)
#define HAS 1
#else
#define HAS 0
#endif

static int calls;
static char buf[64];
static char *at(int i) { calls++; return buf + i; }

__attribute__((noinline)) static void p_one(const char *p) { __builtin_prefetch(p); }
__attribute__((noinline)) static void p_two(const char *p) { __builtin_prefetch(p, 1); }
__attribute__((noinline)) static void p_nta(const char *p) { __builtin_prefetch(p, 0, 0); }
__attribute__((noinline)) static void p_t2(const char *p) { __builtin_prefetch(p + 8, 0, 1); }
__attribute__((noinline)) static void p_t1(const char *p) { __builtin_prefetch(p + 16, 0, 2); }
__attribute__((noinline)) static void p_t0(const char *p) { __builtin_prefetch(p + 24, 0, 3); }
__attribute__((noinline)) static void p_w0(const char *p) { __builtin_prefetch(p, 1, 0); }
__attribute__((noinline)) static void p_w3(const char *p) { __builtin_prefetch(p, 1, 3); }
__attribute__((noinline)) static int p_side(int i)
{
    __builtin_prefetch(at(i), 0, 1);
    __builtin_prefetch(at(i + 1));
    return calls;
}
__attribute__((noinline)) static long p_sum(const long *a, int n)
{
    long s = 0;
    int i;
    for (i = 0; i < n; i++) {
        __builtin_prefetch(&a[i + 64], 0, 3);   /* (past the end: a hint) */
        s += a[i] * (i + 1);
    }
    return s;
}
__attribute__((noinline)) static long p_list(long **l, int n)
{
    long s = 0;
    while (n-- > 0) {
        __builtin_prefetch(l[1]);
        s += **l++;
    }
    return s;
}

int main(void)
{
    static long a[200], v[8], *l[9];
    int i;
    for (i = 0; i < 200; i++)
        a[i] = i * 7 - 300;
    for (i = 0; i < 8; i++)
        v[i] = i * i, l[i] = &v[7 - i];
    l[8] = 0;
    p_one(buf), p_two(buf), p_nta(buf), p_t2(buf), p_t1(buf), p_t0(buf), p_w0(buf), p_w3(buf);
    p_one(0), p_nta((const char *)16), p_t0(buf + 4096);
    __builtin_prefetch(at(3), 1, 2);
    i = p_side(5);
    printf("has %d side %d", HAS, i);
    i = p_side(60);
    printf(" %d calls %d\n", i, calls);
    printf("sum %ld list %ld\n", p_sum(a, 200), p_list(l, 8));
    return 0;
}
