/* isnan, isinf and isfinite as comparisons (__builtin_isnan,
   __builtin_isinf, __builtin_isfinite: one ucomis and the parity flag),
   and x != x, x == x of one value (gen_opf, ir_fcmp_same: jp or setp
   alone), as values and as branches, on float, double and long double:
   zeros, ones, the largest and smallest, infinities, NaNs of both signs,
   a long double beyond double's range; each argument read once. The
   expected output is gcc's. */
#include <stdio.h>

#define CHECKS(T, N) \
    __attribute__((noinline)) static int val_##N(T x) \
    { \
        return __builtin_isnan(x) + 2 * __builtin_isinf(x) + 4 * __builtin_isfinite(x) \
            + 8 * (x != x) + 16 * (x == x); \
    } \
    __attribute__((noinline)) static int br_##N(T x) \
    { \
        int r = 0; \
        if (__builtin_isnan(x)) r += 1; \
        if (__builtin_isinf(x)) r += 2; \
        if (__builtin_isfinite(x)) r += 4; \
        if (x != x) r += 8; \
        if (x == x) r += 16; \
        if (!__builtin_isnan(x) && x > 1) r += 32; \
        if (__builtin_isnan(x) || __builtin_isinf(x)) r += 64; \
        return r; \
    } \
    static void run_##N(void) \
    { \
        volatile T z = 0, one = 1; \
        T v[10]; \
        int i, n = 0; \
        v[0] = z, v[1] = -z, v[2] = one, v[3] = -one * 1e30f; \
        v[4] = one / z, v[5] = -one / z, v[6] = z / z, v[7] = -(z / z); \
        v[8] = one * 1e-30f, v[9] = v[4] - v[4]; \
        printf(#N ":"); \
        for (i = 0; i < 10; i++) { \
            T k = v[i]; \
            int j = 0; \
            printf(" %d/%d", val_##N(k), br_##N(k)); \
            /* (read once) */ \
            j += __builtin_isnan(v[n++ % 10]); \
            j += __builtin_isinf(v[n++ % 10]); \
            (void)j; \
        } \
        printf(" n=%d\n", n); \
    }
CHECKS(float, f)
CHECKS(double, d)
CHECKS(long double, ld)

int main(void)
{
    volatile long double big = 1e300L;
    run_f();
    run_d();
    run_ld();
    big = big * big * big; /* (beyond double's range, finite) */
    printf("big: %d %d %d\n", __builtin_isnan(big), __builtin_isinf(big), __builtin_isfinite(big));
    return 0;
}
