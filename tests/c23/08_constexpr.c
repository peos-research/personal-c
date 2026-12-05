/* C23 constexpr: objects at file and block scope, in constant expressions
   (array sizes, case labels, static_assert, other initializers), members of
   constexpr structs, compound literals, automatic storage at block scope */
#include <stdio.h>
#include <stddef.h>

constexpr int N = 4;
constexpr unsigned long long BIG = 0xffffffffffffffffULL;
constexpr double PI = 3.25;
constexpr float F = 0.5f;
constexpr char C = 'x';
constexpr bool B = true;
constexpr int *NP = nullptr;
constexpr int M = N * 2 + 1;
static int arr[N];
static_assert(M == 9);
enum { E = N + 1 };
struct P { int x, y; };
constexpr struct P pt = { 1, 2 };
static_assert(pt.y == 2);
constexpr struct P pt2 = pt;
union U { int i; float f; };
constexpr union U u1 = { .i = 7 };
static_assert(u1.i == 7);
struct S { char c; struct { unsigned short w : 6; short x : 7; }; bool b : 1; };
constexpr struct S bits = { 11, 33, -44, 1 };
static_assert(bits.w == 33 && bits.x == -44 && bits.b);
static const int *addr = &N;
constexpr int *p1 = 0;
constexpr const int *p2 = p1;
static_assert(_Generic(typeof(p1), int *const: 1, default: 0));
static_assert(_Generic(typeof(p2), const int *const: 1, default: 0));

static void local(int depth, const int *prev)
{
    constexpr int L = 55;  /* automatic: a new object in each call */
    static constexpr int SL = 66;
    static_assert(L == 55 && SL == 66);
    if (depth)
        printf("%d %d ", &L != prev, *prev);
    if (depth < 2)
        local(depth + 1, &L);
}

int main(void)
{
    constexpr int L = 3;
    int not_vla[L];
    switch (2) { case L - 1: printf("case\n"); break; }
    static_assert(L == 3, "L");
    printf("%zu %zu %llu %g %g %c %d %p\n", sizeof arr / sizeof *arr,
           sizeof not_vla / sizeof *not_vla, BIG, PI, (double)F, C, B, (void *)NP);
    printf("%d %d %d %d %d %d\n", M, E, pt2.y, *addr, *&L, u1.i);
    printf("%d %d\n", _Generic(N, int: 1, default: 0), bits.x);
    static_assert((constexpr int){13} + 29 == (constexpr int){42});
    static_assert((constexpr struct P){3, 4}.y == 4);
    local(0, nullptr);
    printf("\n");
    return 0;
}
