/* Values made long double while another long double waits on the x87 stack:
   a call's arguments, a binary operator's operands, from float and double
   variables (gen_cvt_ftof asked for the register by its class, so the one
   that waited was not saved: f(x, y) with two floats got a NaN and y, and
   isless and the other quiet comparisons, long double functions where the
   compiler has no builtin for them, were wrong of two floats). Every
   order of two and three arguments out of float, double, long double, int,
   unsigned, long and a constant; nested calls; the comparisons as libc's
   math.h writes them. Checks itself. */
#include <stdio.h>

#define NI __attribute__((noinline))
typedef long double ld;

static int failed;
NI static void two(int line, ld a, ld b, ld x, ld y)
{
    if (a != x || b != y)
        failed++, printf("line %d: %g %g, not %g %g\n", line, (double)a, (double)b, (double)x, (double)y);
}
NI static void three(int line, ld a, ld b, ld c, ld x, ld y, ld z)
{
    if (a != x || b != y || c != z)
        failed++, printf("line %d: %g %g %g, not %g %g %g\n", line, (double)a, (double)b, (double)c, (double)x, (double)y, (double)z);
}
NI static ld sub(ld a, ld b) { return a - b; }
NI static ld last(int n, ld a, double d, ld b, float f) { return n == 1 ? a : n == 2 ? d : n == 3 ? b : f; }

static inline int unord(ld x, ld y) { return x != x || y != y; }
static inline int less(ld x, ld y) { return !unord(x, y) && x < y; }
static inline int differ(ld x, ld y) { return !unord(x, y) && x != y; }
NI static int funord(float a, float b) { return unord((ld)a, (ld)b); }
NI static int dunord(double a, double b) { return unord((ld)a, (ld)b); }
NI static int fless(float a, float b) { return less((ld)a, (ld)b); }
NI static int dless(double a, double b) { return less((ld)a, (ld)b); }
NI static int fdiffer(float a, double b) { return differ((ld)a, (ld)b); }

NI static ld fsub(float a, float b) { return (ld)a - (ld)b; }
NI static ld dsub(double a, double b) { return (ld)a - (ld)b; }
NI static ld dexpr(double a, double b, float c, float d) { return ((ld)a - (ld)b) * ((ld)c - (ld)d); }
NI static ld iexpr(int a, double b, float c, long d) { return ((ld)a - (ld)b) / ((ld)c - (ld)d); }

/* each kind of value: a float 2, a double 3, a long double 4, an int 5, an unsigned 6, a long 7, a constant 8 */
#define EACH2(M, A, a) M(A, a, f, 2) M(A, a, d, 3) M(A, a, l, 4) M(A, a, i, 5) M(A, a, u, 6) M(A, a, n, 7) M(A, a, 8.0L, 8)
#define PAIR(A, a, B, b) two(__LINE__, A, B, a, b); three(__LINE__, A, B, A, a, b, a); three(__LINE__, A, A, B, a, a, b); \
    three(__LINE__, d, A, B, 3, a, b); three(__LINE__, A, B, f, a, b, 2); if ((ld)(A) - (ld)(B) != (ld)((a) - (b))) \
        failed++, printf("line %d: a difference\n", __LINE__);

NI static void pairs(float f, double d, ld l, int i, unsigned u, long n)
{
    EACH2(PAIR, f, 2)
    EACH2(PAIR, d, 3)
    EACH2(PAIR, l, 4)
    EACH2(PAIR, i, 5)
    EACH2(PAIR, u, 6)
    EACH2(PAIR, n, 7)
    EACH2(PAIR, 8.0L, 8)
}

int main(void)
{
    volatile float f = 2, g = 5, nan = 0;
    volatile double d = 3, e = 7;

    pairs(2, 3, 4, 5, 6, 7);
    nan = nan / nan;
    printf("pairs %d\n", failed);
    printf("nested %g %g\n", (double)sub(sub(f, d), sub(g, e)), (double)sub(sub(f, sub(d, g)), e));
    printf("last %g %g %g %g\n", (double)last(1, f, d, g, (float)e), (double)last(2, f, d, g, (float)e),
           (double)last(3, f, d, g, (float)e), (double)last(4, f, d, g, (float)e));
    printf("unordered %d %d %d %d %d\n", funord(f, g), dunord(d, e), funord(nan, g), funord(f, nan), dunord(nan, nan));
    printf("less %d %d %d %d %d %d\n", fless(f, g), fless(g, f), dless(d, e), dless(e, d), fless(nan, f), dless(d, nan));
    printf("differ %d %d %d\n", fdiffer(f, d), fdiffer(f, 2), fdiffer(nan, 2));
    printf("expressions %g %g %g %g\n", (double)fsub(f, g), (double)dsub(e, d), (double)dexpr(e, d, f, g), (double)iexpr(9, d, g, 3));
    return failed != 0;
}
