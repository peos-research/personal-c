/* The predefined macros of the x86-64 levels' extensions, as gcc's (but
   __SSE__ and __SSE2__, which pecc leaves undefined: PECC.md TV.4): the
   ones defined, by name. At the default level here (x86-64-v3); code.rc
   compiles it at x86-64, x86-64-v2, x86-64-v3 and with
   -mgeneral-regs-only against gcc's lists. */
#include <stdio.h>

static const char *const defined[] = {
#ifdef __MMX__
    "MMX",
#endif
#ifdef __MMX_WITH_SSE__
    "MMX_WITH_SSE",
#endif
#ifdef __FXSR__
    "FXSR",
#endif
#ifdef __SSE_MATH__
    "SSE_MATH",
#endif
#ifdef __SSE2_MATH__
    "SSE2_MATH",
#endif
#ifdef __SSE3__
    "SSE3",
#endif
#ifdef __SSSE3__
    "SSSE3",
#endif
#ifdef __SSE4_1__
    "SSE4_1",
#endif
#ifdef __SSE4_2__
    "SSE4_2",
#endif
#ifdef __POPCNT__
    "POPCNT",
#endif
#ifdef __CRC32__
    "CRC32",
#endif
#ifdef __LAHF_SAHF__
    "LAHF_SAHF",
#endif
#ifdef __GCC_HAVE_SYNC_COMPARE_AND_SWAP_1
    "CAS1",
#endif
#ifdef __GCC_HAVE_SYNC_COMPARE_AND_SWAP_2
    "CAS2",
#endif
#ifdef __GCC_HAVE_SYNC_COMPARE_AND_SWAP_4
    "CAS4",
#endif
#ifdef __GCC_HAVE_SYNC_COMPARE_AND_SWAP_8
    "CAS8",
#endif
#ifdef __GCC_HAVE_SYNC_COMPARE_AND_SWAP_16
    "CAS16",
#endif
#ifdef __AVX__
    "AVX",
#endif
#ifdef __AVX2__
    "AVX2",
#endif
#ifdef __BMI__
    "BMI",
#endif
#ifdef __BMI2__
    "BMI2",
#endif
#ifdef __F16C__
    "F16C",
#endif
#ifdef __FMA__
    "FMA",
#endif
#ifdef __FP_FAST_FMA
    "FP_FAST_FMA",
#endif
#ifdef __FP_FAST_FMAF
    "FP_FAST_FMAF",
#endif
#ifdef __LZCNT__
    "LZCNT",
#endif
#ifdef __MOVBE__
    "MOVBE",
#endif
#ifdef __XSAVE__
    "XSAVE",
#endif
#ifdef __PCLMUL__
    "PCLMUL",
#endif
#ifdef __AVX512F__
    "AVX512F",
#endif
#ifdef __SIZEOF_INT128__
    "INT128",
#endif
    0
};

#ifdef CPU_SUPPORTS
/* code.rc: __builtin_cpu_supports of each of gcc 15's x86-64-v1 to v4
   names, the same whatever the level built for (constant or asked) */
#define T(n) printf("%s %d\n", n, !!__builtin_cpu_supports(n));
static void supports(void)
{
    __builtin_cpu_init();
    T("cmpxchg16b") T("lahf_lm") T("xsave") T("osxsave") T("x86-64") T("x86-64-v2")
    T("x86-64-v3") T("x86-64-v4") T("mmx") T("sse") T("sse2") T("cmov") T("popcnt") T("lzcnt")
    T("abm") T("movbe") T("f16c") T("fma") T("bmi") T("bmi2") T("avx") T("avx2") T("sse4.1")
    T("sse4.2") T("ssse3") T("sse3") T("pclmul") T("aes") T("gfni") T("vaes") T("vpclmulqdq")
    T("avx512f") T("avx512bw") T("avx512cd") T("avx512dq") T("avx512vl") T("avx512vnni") T("avx512vbmi")
    T("avx512vbmi2") T("avx512ifma") T("avx512bitalg") T("avx512vpopcntdq") T("avx512bf16")
    T("avx512vp2intersect")
}
#endif

int main(void)
{
    int i;
#ifdef CPU_SUPPORTS
    supports();
    return 0;
#endif
    for (i = 0; defined[i]; i++)
        printf("%s%s", i ? " " : "", defined[i]);
    printf("\n");
    return 0;
}
