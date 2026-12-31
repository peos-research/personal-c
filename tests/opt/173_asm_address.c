/* An asm statement whose operand in memory has its address in r8 or above:
   the first eight registers are taken (pecc printed (%mm0) for it and refused
   its own text; found by peccfuzz, igen 3932). */
#include <stdio.h>

typedef unsigned long u64;

static __attribute__((noinline)) u64 one(u64 *p, u64 v)
{
    __asm__("addq $5, %0" : "+m"(p[2]) : : "cc", "rax", "rcx", "rdx", "rbx", "rsi", "rdi");
    return p[2] + v;
}

static __attribute__((noinline)) u64 three(u64 *p, u64 *q, u64 *r, u64 v)
{
    __asm__("movq %1, %%rax\n\taddq %3, %%rax\n\tmovq %%rax, %0\n\taddq %%rax, %2"
            : "=m"(p[1]), "+m"(q[2]), "+m"(r[3]) : "r"(v) : "cc", "rax", "rcx", "rdx", "rbx", "rsi", "rdi");
    return p[1] * 3 + q[2] * 5 + r[3];
}

/* the variables of a loop in registers, as the program had it */
static __attribute__((noinline)) u64 around(u64 a, u64 b, u64 *p, u64 *q)
{
    u64 r = 26;
    for (int i = 9; i >= 0; i -= 3)
        r = r * 3 + (u64)i, p[i] += q[0];
    __asm__("addq %1, %0" : "+m"(p[2]) : "r"(a + r) : "cc", "rcx", "rdx");
    r += q[2];
    for (int i = 0; i < 4; i++)
        r = r * 7 + p[i] + (a ^ b);
    return r;
}

int main(void)
{
    u64 a[16], b[16], c[16];
    for (int i = 0; i < 16; i++)
        a[i] = (u64)i * 11, b[i] = (u64)i * 101, c[i] = (u64)i * 1009;
    printf("%lu\n", one(a, 7));
    printf("%lu\n", three(a, b, c, 12345));
    printf("%lu\n", around(3, 4, a, b));
    printf("%lu %lu %lu\n", a[1], a[2], c[3]);
    return 0;
}
