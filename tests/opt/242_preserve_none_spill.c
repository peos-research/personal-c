/* A call of a preserve_none function whose arguments need more registers
 * than there are: a value kept in the frame meanwhile and an argument had the
 * same slot (seen at -O2 -fno-opt-ir -fno-opt-regs). */
#include <stdint.h>
#include <stdio.h>
#define NONE __attribute__((preserve_none))
typedef NONE uint64_t (*step)(uint64_t left, uint64_t v, uint64_t w, unsigned char *m, double x);
NONE static uint64_t step0(uint64_t left, uint64_t v, uint64_t w, unsigned char *m, double x);
NONE static uint64_t step1(uint64_t left, uint64_t v, uint64_t w, unsigned char *m, double x);
static const step steps[2] = { step0, step1 };

NONE __attribute__((noinline)) static uint64_t step0(uint64_t left, uint64_t v, uint64_t w, unsigned char *m, double x)
{
    if (!left)
        return v ^ w * 3 ^ (x > 1);
    v += w >> 1;
    __attribute__((musttail)) return steps[v & 1](left - 1, v + 1, w ^ left, m, x);
}
NONE __attribute__((noinline)) static uint64_t step1(uint64_t left, uint64_t v, uint64_t w, unsigned char *m, double x)
{
    if (!left)
        return v ^ w * 5;
    m[left & 15] ^= (unsigned char)v;
    __attribute__((musttail)) return step0(left - 1, w, v, m, x);
}
NONE __attribute__((noinline)) static uint64_t six(uint64_t a, uint64_t b, uint64_t c, uint64_t d, uint64_t e, uint64_t f)
{
    return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13;
}
__attribute__((noinline)) static uint64_t calls(uint64_t a, uint64_t b)
{
    return a * 3 + six(a - 1, a + b, a ^ b, a * b, a << (b & 7), b >> (a & 7)) * 2 + six(b, a & b, a | b, ~a, -b, a - b);
}

/* step0 as a loop */
static uint64_t steps_want(volatile uint64_t left, volatile uint64_t v, volatile uint64_t w, volatile unsigned char *m)
{
    for (int at = 0;; left--) {
        uint64_t old = v, old_w = w;
        if (!left)
            return at ? v ^ w * 5 : v ^ w * 3 ^ 1;
        if (!at) {
            old += old_w >> 1;
            v = old + 1, w = old_w ^ left;
            at = old & 1;
        } else {
            m[left & 15] ^= (unsigned char)old;
            v = old_w, w = old;
            at = 0;
        }
    }
}

int main(void)
{
    unsigned char m[16] = { 0 }, n[16] = { 0 };
    for (uint64_t i = 0; i < 50; i++)
        if (step0(i, i * 7, i * 1000, m, 2.0) != steps_want(i, i * 7, i * 1000, n) || m[3] != n[3])
            printf("%d steps: wrong\n", (int)i);
    printf("%llu\n", (unsigned long long)calls(1000, 77));
    return 0;
}
