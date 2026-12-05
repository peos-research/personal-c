/* __has_builtin: 1 for builtins pecc makes (the bit ones, the byte swaps,
   math, the overflow ones, __builtin_expect and the others of the parser,
   the __atomic_ ones, the C library's under __builtin_, the vector ones,
   the macros), 0 for names it does not know;
   #ifdef, defined and #elifdef see it. Then the builtins it says it has,
   used. The expected output is gcc's. */
#include <stdio.h>

#define B(x) printf("%s %d\n", #x, x)

int main(void)
{
    int n = 0;
#ifdef __has_builtin
    n |= 1;
#endif
#if defined(__has_builtin) && defined __has_builtin
    n |= 2;
#endif
#if 0
#elifdef __has_builtin
    n |= 4;
#endif
    printf("defined %d\n", n);
#if __has_builtin(__builtin_clz) && __has_builtin(__builtin_clzl) && __has_builtin(__builtin_clzll) \
    && __has_builtin(__builtin_ctz) && __has_builtin(__builtin_ctzl) && __has_builtin(__builtin_ctzll) \
    && __has_builtin(__builtin_ffs) && __has_builtin(__builtin_ffsll) && __has_builtin(__builtin_popcount) \
    && __has_builtin(__builtin_popcountll) && __has_builtin(__builtin_parity) && __has_builtin(__builtin_parityll)
    printf("bits 1\n");
#endif
#if __has_builtin(__builtin_bswap16) && __has_builtin(__builtin_bswap32) && __has_builtin(__builtin_bswap64)
    printf("bswap 1\n");
#endif
#if __has_builtin(__builtin_sqrt) && __has_builtin(__builtin_fabsf) && __has_builtin(__builtin_fma) \
    && __has_builtin(__builtin_copysign) && __has_builtin(__builtin_lrint)
    printf("math 1\n");
#endif
#if __has_builtin(__builtin_expect) && __has_builtin(__builtin_unreachable) && __has_builtin(__builtin_constant_p) \
    && __has_builtin(__builtin_add_overflow) && __has_builtin(__builtin_umulll_overflow) \
    && __has_builtin(__builtin_choose_expr) && __has_builtin(__builtin_types_compatible_p) \
    && __has_builtin(__builtin_frame_address) && __has_builtin(__builtin_shufflevector) \
    && __has_builtin(__builtin_convertvector) && __has_builtin(__builtin_cpu_supports)
    printf("parser 1\n");
#endif
#if __has_builtin(__atomic_load) && __has_builtin(__atomic_fetch_add) && __has_builtin(__atomic_compare_exchange)
    printf("atomic 1\n");
#endif
#if __has_builtin(__builtin_memcpy) && __has_builtin(__builtin_memset) && __has_builtin(__builtin_strlen) \
    && __has_builtin(__builtin_alloca) && __has_builtin(__builtin_offsetof) && __has_builtin(__builtin_va_arg)
    printf("libc 1\n");
#endif
#if defined __x86_64__ && __has_builtin(__builtin_ia32_pmovmskb128)
    printf("vector 1\n");
#elif !defined __x86_64__
    printf("vector 1\n");
#endif
#if !__has_builtin(__builtin_no_such_thing) && !__has_builtin(no_such_thing) \
    && !__has_builtin(__builtin_ia32_no_such_thing) && !__has_builtin(main)
    printf("unknown 0\n");
#endif
    {
        volatile unsigned long long x = 0x00f0000000000100ull;
        unsigned r;
        B(__builtin_ctzll(x));
        B(__builtin_clzll(x));
        B(__builtin_popcountll(x));
        B(__builtin_ffsll((long long)x));
        B((unsigned long long)__builtin_bswap64(x) == 0x000100000000f000ull);
        B(__builtin_add_overflow(0xffffffffu, 1u, &r));
        B(r);
    }
    return 0;
}
