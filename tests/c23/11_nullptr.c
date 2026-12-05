/* C23 nullptr and nullptr_t: conversions, comparisons, ?: types */
#include <stdio.h>
#include <stddef.h>

#define COND(v, a, b) static_assert(v == _Generic(0 ? (a) : (b), nullptr_t: 1, void *: 2, int *: 3))

COND(1, nullptr, nullptr);
COND(2, nullptr, (void *)0);
COND(3, nullptr, (int *)0);
COND(2, (void *)nullptr, (int *)0); /* (void *)nullptr: no null pointer constant */
COND(3, (int *)nullptr, (void *)0);
COND(2, (int *)nullptr, (void *)nullptr);
COND(1, nullptr, (nullptr_t)0);

static_assert(sizeof(nullptr_t) == sizeof(void *));
static_assert(nullptr == nullptr && !nullptr);
static_assert(_Generic(nullptr, nullptr_t: 1, void *: 2, default: 0) == 1);

nullptr_t g0;
nullptr_t g1 = 0;
nullptr_t g2 = {};
constexpr nullptr_t cn = nullptr;
static_assert(cn == nullptr);

static int f(int *p, nullptr_t n) { return p == n; }

int main(void)
{
    int x = 1, *p = &x, *q = nullptr;
    void (*fp)(void) = nullptr;
    bool b = nullptr;
    printf("%d %d %d %d\n", p != nullptr, q == nullptr, fp == nullptr, b);
    printf("%d %d %d\n", f(q, nullptr), f(p, g0), g1 == g2);
    if (nullptr)
        printf("wrong\n");
    if (!nullptr)
        printf("not\n");
    return 0;
}
