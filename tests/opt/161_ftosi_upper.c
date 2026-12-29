/* a float truncated to 64 bits, then its low 32 bits as unsigned: the
   upper half of the truncation is not zero (val_bits of IR_FTOSI in
   peccir.c gave the source's width; the zero extension was left out) */
#include <stdio.h>
#define N __attribute__((noinline))
N unsigned long a(float f) { return (unsigned)(long)f; }
N unsigned long b(double f) { return (unsigned)(long)f; }
N unsigned long c(float f) { return (unsigned long)(unsigned)(long long)f + 1; }
N unsigned long d(float f, unsigned long k) { return k + (unsigned)(long)(f * 2); }
N long e(float f) { return (long)f; }
N unsigned long g(float f) { return (unsigned)(int)f; }
int main(void)
{
    static const float v[] = { -1.0f, 5e10f, -3e9f, 7.9f, 4294967296.0f };
    for (int i = 0; i < 5; i++)
        printf("%lx %lx %lx %lx %lx %lx\n", a(v[i]), b(v[i]), c(v[i]), d(v[i], 5), e(v[i]), i == 0 || i == 3 ? g(v[i]) : 0);
    return 0;
}
