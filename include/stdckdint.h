/* C23 <stdckdint.h>: ckd_add, ckd_sub, ckd_mul store the result of the
   operation, wrapped to the type of *r, and return true if it did not fit.
   x86_64: pecc's __builtin_add_overflow and kin (as GCC's header). Other
   targets (no __int128 for 64-bit operands there): the exact result is
   computed here as a sign and a 128-bit magnitude. Each argument is
   evaluated once. */
#ifndef _STDCKDINT_H
#define _STDCKDINT_H

#define __STDC_VERSION_STDCKDINT_H__ 202311L

#ifdef __x86_64__
#define ckd_add(r, a, b) ((_Bool)__builtin_add_overflow((a), (b), (r)))
#define ckd_sub(r, a, b) ((_Bool)__builtin_sub_overflow((a), (b), (r)))
#define ckd_mul(r, a, b) ((_Bool)__builtin_mul_overflow((a), (b), (r)))
#else

typedef struct { unsigned long long m; int neg; } __pecc_ckd_v;

static inline __pecc_ckd_v __pecc_ckd_u(unsigned long long x)
{
    __pecc_ckd_v v = { x, 0 };
    return v;
}

static inline __pecc_ckd_v __pecc_ckd_s(long long x)
{
    __pecc_ckd_v v = { x < 0 ? -(unsigned long long)x : (unsigned long long)x, x < 0 };
    return v;
}

#define __pecc_ckd_val(x) _Generic((x), \
    unsigned char: __pecc_ckd_u, unsigned short: __pecc_ckd_u, \
    unsigned int: __pecc_ckd_u, unsigned long: __pecc_ckd_u, \
    unsigned long long: __pecc_ckd_u, default: __pecc_ckd_s)(x)

/* op: 0 add, 1 sub, 2 mul; *r has 'size' bytes */
static inline _Bool __pecc_ckd(void *r, int size, int rsigned,
                              __pecc_ckd_v a, __pecc_ckd_v b, int op)
{
    unsigned long long lo, hi = 0, w;
    int neg, bits = size * 8;

    if (op == 1)
        b.neg = b.m ? !b.neg : 0;
    if (op < 2) {
        if (a.neg == b.neg)
            lo = a.m + b.m, hi = lo < a.m, neg = a.neg;
        else if (a.m >= b.m)
            lo = a.m - b.m, neg = a.neg;
        else
            lo = b.m - a.m, neg = b.neg;
    } else {
        unsigned long long a0 = a.m & 0xffffffff, a1 = a.m >> 32;
        unsigned long long b0 = b.m & 0xffffffff, b1 = b.m >> 32;
        unsigned long long p00 = a0 * b0, p01 = a0 * b1, p10 = a1 * b0;
        unsigned long long mid = (p00 >> 32) + (p01 & 0xffffffff) + (p10 & 0xffffffff);
        lo = (p00 & 0xffffffff) | (mid << 32);
        hi = a1 * b1 + (p01 >> 32) + (p10 >> 32) + (mid >> 32);
        neg = a.neg != b.neg;
    }
    if (!lo && !hi)
        neg = 0;
    w = neg ? -lo : lo;
    switch (size) {
    case 1: *(unsigned char *)r = w; break;
    case 2: *(unsigned short *)r = w; break;
    case 4: *(unsigned int *)r = w; break;
    default: *(unsigned long long *)r = w; break;
    }
    if (hi)
        return 1;
    if (neg)
        return !rsigned || lo > 1ULL << (bits - 1);
    if (rsigned)
        return lo > (1ULL << (bits - 1)) - 1;
    return bits < 64 && lo > (1ULL << bits) - 1;
}

#define __pecc_ckd_op(r, a, b, op) \
    __pecc_ckd((r), sizeof *(r), (typeof(*(r)))-1 < 0, \
              __pecc_ckd_val(a), __pecc_ckd_val(b), op)
#define ckd_add(r, a, b) __pecc_ckd_op(r, a, b, 0)
#define ckd_sub(r, a, b) __pecc_ckd_op(r, a, b, 1)
#define ckd_mul(r, a, b) __pecc_ckd_op(r, a, b, 2)
#endif

#endif /* _STDCKDINT_H */
