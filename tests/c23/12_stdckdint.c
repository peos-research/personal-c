/* C23 <stdckdint.h>: ckd_add, ckd_sub, ckd_mul on all integer types (pseudo-random, edge biased) */
#include <stdio.h>
#include <stdckdint.h>
#include <limits.h>

static unsigned long long seed = 88172645463325252ULL;
static unsigned long long rnd(void) {
    seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
    /* bias towards edges */
    switch (seed % 8) {
    case 0: return 0; case 1: return (unsigned long long)-1; case 2: return 1ULL << (seed % 64);
    case 3: return (1ULL << (seed % 64)) - 1; case 4: return -(1ULL << (seed % 64));
    default: return seed;
    }
}

#define T3(R, A, B) do { \
    A a = (A)rnd(); B b = (B)rnd(); R r1, r2, r3; \
    int o1 = ckd_add(&r1, a, b), o2 = ckd_sub(&r2, a, b), o3 = ckd_mul(&r3, a, b); \
    h = h * 31 + o1 * 7 + o2 * 3 + o3 + (unsigned long long)r1 * 5 + (unsigned long long)r2 * 11 + (unsigned long long)r3 * 13; \
} while (0)

#define TB(R) T3(R, signed char, unsigned long long); T3(R, int, int); T3(R, long long, unsigned); \
    T3(R, unsigned long long, long long); T3(R, short, unsigned short); T3(R, unsigned, long)

int main(void) {
    unsigned long long h = 0;
    for (int i = 0; i < 20000; i++) {
        TB(signed char); TB(unsigned char); TB(short); TB(unsigned short);
        TB(int); TB(unsigned); TB(long); TB(unsigned long); TB(long long); TB(unsigned long long);
    }
    int r; int o = ckd_add(&r, INT_MAX, 1);
    printf("%llx %d %d\n", h, o, r);
    return 0;
}
