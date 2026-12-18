/* x ? __builtin_ctz(x) : 32 and its kin (clz, the 64-bit forms, the
   condition either way round, == 0 and != 0) where the level has BMI1's
   tzcnt and LZCNT's lzcnt: the count alone, which is the width for 0
   (peccir.c's ir_fold_consts); bsf and bsr with the test below. Over 0,
   one bit at each end, all bits. The expected output is gcc's. */
#include <stdio.h>

#define NI __attribute__((noinline)) static

NI int ctz0(unsigned x) { return x ? __builtin_ctz(x) : 32; }
NI int clz0(unsigned x) { return x ? __builtin_clz(x) : 32; }
NI int ctz0n(unsigned x) { return x == 0 ? 32 : __builtin_ctz(x); }
NI int clz0n(unsigned x) { return x != 0 ? __builtin_clz(x) : 32; }
NI long ctz64(unsigned long x) { return x ? __builtin_ctzl(x) : 64; }
NI int clz64(unsigned long long x) { return x == 0 ? 64 : __builtin_clzll(x); }
NI int ctzother(unsigned x) { return x ? __builtin_ctz(x) : 31; }
NI int ctzwide(unsigned long x) { return x ? __builtin_ctzl(x) : 32; }

int main(void)
{
    static const unsigned long v[] = { 0, 1, 2, 0x80000000, 0xffffffff, 0x100000000, 0x8000000000000000,
                                       0xffffffffffffffff, 0x0000f00000000000, 0x30 };
    for (int i = 0; i < (int)(sizeof v / sizeof *v); i++) {
        unsigned long x = v[i];
        printf("%lx: %d %d %d %d %ld %d %d %d\n", x, ctz0(x), clz0(x), ctz0n(x), clz0n(x), ctz64(x), clz64(x),
               ctzother(x), ctzwide(x));
    }
    return 0;
}
