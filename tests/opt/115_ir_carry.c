/* Carries and overflows by the flags: unsigned __int128 + and - one add
   and adc, sub and sbb (xs_adc2), a two-word sum of limbs, the swap of a
   pair of argument registers an xchg (xs_pmove_swap, not through xmm15);
   __builtin_add_overflow, sub_overflow and mul_overflow and <stdckdint.h>
   of one type of 32 or 64 bits: add or sub then seto or setb, an unsigned
   64-bit multiply's mul (the front's gen_ovf, the selector's xs_ovf), a
   branch on one, a _p form, and mixed types (the exact value in a wider
   type, as before). Over the carries' and the overflows' edges. The
   expected output is gcc's. */
#include <limits.h>
#include <stdckdint.h>
#include <stdio.h>

#define NI __attribute__((noinline)) static
typedef unsigned __int128 u128;

NI u128 add128(u128 a, u128 b) { return a + b; }
NI u128 sub128(u128 a, u128 b) { return a - b; }
NI u128 addk(u128 a) { return a + 5; }
NI u128 subhk(u128 a, unsigned long b) { return a - b; }
NI void acc(unsigned long *r, const unsigned long *a, const unsigned long *b)
{
    u128 t = (u128)a[0] + b[0];
    r[0] = (unsigned long)t;
    t = (t >> 64) + a[1] + b[1];
    r[1] = (unsigned long)t;
    r[2] = (unsigned long)(t >> 64);
}
NI int addov(long a, long b, long *r) { return __builtin_add_overflow(a, b, r); }
NI int uaddov(unsigned long a, unsigned long b, unsigned long *r) { return __builtin_add_overflow(a, b, r); }
NI int subov(long a, long b, long *r) { return __builtin_sub_overflow(a, b, r); }
NI int usubov(unsigned long a, unsigned long b, unsigned long *r) { return __builtin_sub_overflow(a, b, r); }
NI int mulov(unsigned long a, unsigned long b, unsigned long *r) { return __builtin_mul_overflow(a, b, r); }
NI int smulov(long a, long b, long *r) { return __builtin_mul_overflow(a, b, r); }
NI int addov32(int a, int b, int *r) { return __builtin_add_overflow(a, b, r); }
NI int uaddov32(unsigned a, unsigned b, unsigned *r) { return __builtin_add_overflow(a, b, r); }
NI int subov32(int a, int b, int *r) { return __builtin_sub_overflow(a, b, r); }
NI int usubov32(unsigned a, unsigned b, unsigned *r) { return __builtin_sub_overflow(a, b, r); }
NI int mulov32(unsigned a, unsigned b, unsigned *r) { return __builtin_mul_overflow(a, b, r); }
NI int mixed(int a, long b, int *r) { return __builtin_add_overflow(a, b, r); }
NI int mixedu(long a, long b, unsigned long *r) { return __builtin_sub_overflow(a, b, r); }
NI int ckd(long a, long b, long *r) { return ckd_add(r, a, b) + 2 * ckd_sub(r + 1, a, b); }
NI int ckdu(unsigned long a, unsigned long b, unsigned long *r) { return ckd_mul(r, a, b); }
NI long brov(long a, long b) { long r; if (__builtin_add_overflow(a, b, &r)) return -1; return r; }
NI long brsub(long a, long b) { long r; if (__builtin_sub_overflow(a, b, &r)) return 7; return r; }
NI int addp(long a, long b) { return __builtin_add_overflow_p(a, b, (long)0); }
NI long sumov(const long *a, int n)
{
    long s = 0, t;
    for (int i = 0; i < n; i++) {
        if (__builtin_add_overflow(s, a[i], &t))
            return LONG_MIN;
        s = t;
    }
    return s;
}

static void p128(u128 x) { printf(" %016lx%016lx", (unsigned long)(x >> 64), (unsigned long)x); }

int main(void)
{
    static const unsigned long uv[] = { 0, 1, 2, 0x7fffffffffffffff, 0x8000000000000000, 0xfffffffffffffffe,
                                        0xffffffffffffffff, 0x100000000, 0xffffffff, 0x80000000, 0x7fffffff,
                                        0x123456789abcdef0 };
    int n = sizeof uv / sizeof *uv, i, j;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++) {
            unsigned long a = uv[i], b = uv[j], ru, r3[3], pa[2] = { a, b }, pb[2] = { b, a };
            long rs, rr[2];
            int r32, k;
            unsigned u32;
            printf("%d %d:", i, j);
            p128(add128(((u128)a << 64) | b, ((u128)b << 64) | a));
            p128(sub128(((u128)a << 64) | b, ((u128)b << 64) | a));
            p128(sub128(b, a));
            p128(addk(a));
            p128(subhk(((u128)b << 64) | a, b));
            acc(r3, pa, pb);
            printf(" %lx %lx %lx", r3[0], r3[1], r3[2]);
            k = addov(a, b, &rs);
            printf(" %d:%lx", k, rs);
            k = uaddov(a, b, &ru);
            printf(" %d:%lx", k, ru);
            k = subov(a, b, &rs);
            printf(" %d:%lx", k, rs);
            k = usubov(a, b, &ru);
            printf(" %d:%lx", k, ru);
            k = mulov(a, b, &ru);
            printf(" %d:%lx", k, ru);
            k = smulov(a, b, &rs);
            printf(" %d:%lx", k, rs);
            k = addov32(a, b, &r32);
            printf(" %d:%x", k, r32);
            k = uaddov32(a, b, &u32);
            printf(" %d:%x", k, u32);
            k = subov32(a, b, &r32);
            printf(" %d:%x", k, r32);
            k = usubov32(a, b, &u32);
            printf(" %d:%x", k, u32);
            k = mulov32(a, b, &u32);
            printf(" %d:%x", k, u32);
            k = mixed(a, b, &r32);
            printf(" %d:%x", k, r32);
            k = mixedu(a, b, &ru);
            printf(" %d:%lx", k, ru);
            k = ckd(a, b, rr);
            printf(" %d:%lx:%lx", k, rr[0], rr[1]);
            k = ckdu(a, b, &ru);
            printf(" %d:%lx", k, ru);
            printf(" %lx %lx %d\n", brov(a, b), brsub(a, b), addp(a, b));
        }
    {
        long v[] = { 1, LONG_MAX - 3, 2, 1, -5 };
        printf("%lx %lx\n", sumov(v, 2), sumov(v, 5));
    }
    return 0;
}
