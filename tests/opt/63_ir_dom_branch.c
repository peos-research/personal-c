/* A branch on a condition a branch above it decided (ir_dom_branch): the
   same test again on the path that only the first test's way reaches is a
   jump (inlining makes these: js_malloc_rt's size == 0 and the
   js_arena_malloc copied into it). Each case must give gcc's answers,
   those it must leave too: a block both ways reach, a loop around the test,
   the test again after a merge. The expected output is gcc's. */
#include <stdio.h>
#include <stddef.h>

static unsigned char pool[64];

static void *inner(size_t size)
{
    if (size == 0)
        return pool;               /* (the inlined helper tests again) */
    return size > 32 ? NULL : pool + size;
}

__attribute__((noinline)) static void *outer(size_t size)
{
    if (size == 0)
        return NULL;
    return inner(size);
}

__attribute__((noinline)) static int merged(int x, int y)
{
    int r = 0;
    if (x > 3)
        r += 1;
    else
        r += 2;
    /* (both ways reach here: x > 3 not known) */
    if (x > 3)
        r += 10;
    if (y & 1) {
        if (x > 3)
            r += 100;          /* (not known either: both ways of the first test reach here) */
    }
    return r;
}

__attribute__((noinline)) static int nested(int a, int b)
{
    int r = 0;
    int c = a < b;
    if (c) {
        r += 1;
        if (b > 5)
            r += 2;
        if (c)                 /* (decided: c is true here) */
            r += 4;
        else
            r += 8;
    } else {
        if (c)                 /* (decided: false) */
            r += 16;
        r += 32;
    }
    return r;
}

__attribute__((noinline)) static int looped(int n)
{
    int r = 0;
    for (int i = 0; i < n; i++) {
        int c = (i & 3) == 1;
        if (c)
            r += i;
        if (c)
            r ^= 5;
        else
            r += 1;
    }
    return r;
}

int main(void)
{
    long h = 0;
    for (size_t s = 0; s < 40; s++) {
        void *p = outer(s);
        h = h * 31 + (p ? (long)((unsigned char *)p - pool) + 1 : 0);
    }
    for (int x = 0; x < 8; x++)
        for (int y = 0; y < 3; y++)
            h = h * 7 + merged(x, y) + nested(x, y + 3) * 3;
    printf("%ld %d\n", h, looped(37));
    return 0;
}
