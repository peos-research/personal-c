/* PECC: <cpuid.h>, the interface gcc's and clang's headers give (x86-64):
   __cpuid and __cpuid_count as statements writing their four registers,
   __get_cpuid_max, __get_cpuid and __get_cpuid_count checking the leaf
   against the highest the CPU has (0 when it has not). */
#ifndef _PECC_CPUID_H
#define _PECC_CPUID_H

#define __cpuid(level, a, b, c, d)                                          \
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(level))

#define __cpuid_count(level, count, a, b, c, d)                             \
    __asm__ __volatile__("cpuid" : "=a"(a), "=b"(b), "=c"(c), "=d"(d) : "0"(level), "2"(count))

/* the highest leaf of ext's range (0 or 0x80000000); *sig, if given, the
   vendor's first word */
static __inline unsigned int __get_cpuid_max(unsigned int ext, unsigned int *sig)
{
    unsigned int a, b, c, d;
    __cpuid(ext, a, b, c, d);
    if (sig)
        *sig = b;
    return a;
}

static __inline int __get_cpuid(unsigned int leaf, unsigned int *a, unsigned int *b,
                                unsigned int *c, unsigned int *d)
{
    if (__get_cpuid_max(leaf & 0x80000000u, 0) < leaf)
        return 0;
    __cpuid(leaf, *a, *b, *c, *d);
    return 1;
}

static __inline int __get_cpuid_count(unsigned int leaf, unsigned int sub, unsigned int *a,
                                      unsigned int *b, unsigned int *c, unsigned int *d)
{
    if (__get_cpuid_max(leaf & 0x80000000u, 0) < leaf)
        return 0;
    __cpuid_count(leaf, sub, *a, *b, *c, *d);
    return 1;
}

/* the feature bits code tests most (leaf 1 ecx/edx, leaf 7 ebx/ecx) */
#define bit_SSE3     (1u << 0)
#define bit_PCLMUL   (1u << 1)
#define bit_SSSE3    (1u << 9)
#define bit_FMA      (1u << 12)
#define bit_SSE4_1   (1u << 19)
#define bit_SSE4_2   (1u << 20)
#define bit_MOVBE    (1u << 22)
#define bit_POPCNT   (1u << 23)
#define bit_AES      (1u << 25)
#define bit_XSAVE    (1u << 26)
#define bit_OSXSAVE  (1u << 27)
#define bit_AVX      (1u << 28)
#define bit_F16C     (1u << 29)
#define bit_RDRND    (1u << 30)
#define bit_SSE      (1u << 25)
#define bit_SSE2     (1u << 26)
#define bit_BMI      (1u << 3)
#define bit_AVX2     (1u << 5)
#define bit_BMI2     (1u << 8)
#define bit_AVX512F  (1u << 16)
#define bit_RDSEED   (1u << 18)
#define bit_ADX      (1u << 19)
#define bit_SHA      (1u << 29)
#define bit_VAES     (1u << 9)
#define bit_VPCLMULQDQ (1u << 10)

#endif
