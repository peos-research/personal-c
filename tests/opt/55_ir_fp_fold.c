/* A floating add or multiply in SSE's two-operand form (no VEX:
   -fno-opt-irvex, x86-64 and -v2) whose result takes the second operand's
   register: the operands swap, and a load folded into the instruction must
   be the one of the operand now second. It was the other's: c * x with x
   in the result's register and c a constant read from memory computed
   x * x (pgen's doubles, PECC-RELIABILITY.md CR6). The expected
   output is gcc's (-O0). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static double gd = 0x1.288p+8, ge = -3.25;
static float gf = 1.5f;
static uint32_t g2 = 5;

static unsigned long long bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, 8);
    return (unsigned long long)u;
}

__attribute__((noinline)) static int mul_const(uint8_t l0)
{
    l0 = (uint8_t)(int32_t)gd;           /* gd read before: its register is the result's */
    if (g2 % 0xdca9u) {
        double t0 = -0x1p-3 * gd;
        gd = t0;
    }
    return l0;
}

__attribute__((noinline)) static double add_const(double x)
{
    int k = (int)x;
    double t = 0.75 + x;
    return t + k;
}

__attribute__((noinline)) static double mul_global(double x)
{
    double y = x * 2.0;
    return ge * y + (double)(int)y;
}

__attribute__((noinline)) static float mul_float(float x)
{
    int k = (int)x;
    float t = 0.5f * x;
    return t + (float)k + gf;
}

int main(void)
{
    int r = mul_const(3);
    printf("%d %016llx\n", r, bits(gd));
    r = mul_const(3);
    printf("%d %016llx\n", r, bits(gd));
    printf("%016llx\n", bits(add_const(10.5)));
    printf("%016llx\n", bits(mul_global(1.25)));
    printf("%016llx\n", bits((double)mul_float(7.0f)));
    return 0;
}
