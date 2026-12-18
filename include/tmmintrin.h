/* tmmintrin.h: SSSE3 intrinsics, pecc's (pecc,
   "TV. Vectors in C"). Usable in a function with target("ssse3") (or a
   wider target, or -mssse3); pecc refuses them elsewhere. */
#ifndef _PECC_TMMINTRIN_H
#define _PECC_TMMINTRIN_H

#include <pmmintrin.h>

#define _mm_shuffle_epi8(a, b) ((__m128i)__builtin_ia32_pshufb128(a, b))
#define _mm_abs_epi8(a) ((__m128i)__builtin_ia32_pabsb128(a))
#define _mm_abs_epi16(a) ((__m128i)__builtin_ia32_pabsw128(a))
#define _mm_abs_epi32(a) ((__m128i)__builtin_ia32_pabsd128(a))
#define _mm_hadd_epi16(a, b) ((__m128i)__builtin_ia32_phaddw128(a, b))
#define _mm_hadd_epi32(a, b) ((__m128i)__builtin_ia32_phaddd128(a, b))
#define _mm_hadds_epi16(a, b) ((__m128i)__builtin_ia32_phaddsw128(a, b))
#define _mm_hsub_epi16(a, b) ((__m128i)__builtin_ia32_phsubw128(a, b))
#define _mm_hsub_epi32(a, b) ((__m128i)__builtin_ia32_phsubd128(a, b))
#define _mm_hsubs_epi16(a, b) ((__m128i)__builtin_ia32_phsubsw128(a, b))
#define _mm_maddubs_epi16(a, b) ((__m128i)__builtin_ia32_pmaddubsw128(a, b))
#define _mm_mulhrs_epi16(a, b) ((__m128i)__builtin_ia32_pmulhrsw128(a, b))
#define _mm_sign_epi8(a, b) ((__m128i)__builtin_ia32_psignb128(a, b))
#define _mm_sign_epi16(a, b) ((__m128i)__builtin_ia32_psignw128(a, b))
#define _mm_sign_epi32(a, b) ((__m128i)__builtin_ia32_psignd128(a, b))
/* (a:b) >> n bytes, the low 16 */
#define _mm_alignr_epi8(a, b, n) ((__m128i)__builtin_ia32_palignr128(a, b, (n) * 8))

/* MMX (mmintrin.h): the same on __m64 (the horizontal ones on a's and
   b's 8 bytes side by side) */
#define _mm_abs_pi8(a) __PECC_M64(__builtin_ia32_pabsb128(__PECC_W64(a)))
#define _mm_abs_pi16(a) __PECC_M64(__builtin_ia32_pabsw128(__PECC_W64(a)))
#define _mm_abs_pi32(a) __PECC_M64(__builtin_ia32_pabsd128(__PECC_W64(a)))
#define _mm_hadd_pi16(a, b) __PECC_M64(__builtin_ia32_phaddw128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_hadd_pi32(a, b) __PECC_M64(__builtin_ia32_phaddd128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_hadds_pi16(a, b) __PECC_M64(__builtin_ia32_phaddsw128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_hsub_pi16(a, b) __PECC_M64(__builtin_ia32_phsubw128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_hsub_pi32(a, b) __PECC_M64(__builtin_ia32_phsubd128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_hsubs_pi16(a, b) __PECC_M64(__builtin_ia32_phsubsw128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _mm_maddubs_pi16(a, b) __PECC_M64(__builtin_ia32_pmaddubsw128(__PECC_W64(a), __PECC_W64(b)))
#define _mm_mulhrs_pi16(a, b) __PECC_M64(__builtin_ia32_pmulhrsw128(__PECC_W64(a), __PECC_W64(b)))
#define _mm_sign_pi8(a, b) __PECC_M64(__builtin_ia32_psignb128(__PECC_W64(a), __PECC_W64(b)))
#define _mm_sign_pi16(a, b) __PECC_M64(__builtin_ia32_psignw128(__PECC_W64(a), __PECC_W64(b)))
#define _mm_sign_pi32(a, b) __PECC_M64(__builtin_ia32_psignd128(__PECC_W64(a), __PECC_W64(b)))
/* (an index's bits 7 and 2-0: a's 8 bytes or a zero) */
#define _mm_shuffle_pi8(a, b) __PECC_M64(__builtin_ia32_pshufb128(__PECC_W64(a), \
    (__v2du)__PECC_W64(b) & 0x8787878787878787ull))
/* (a:b) >> n bytes (a the high 8), the low 8 */
#define _mm_alignr_pi8(a, b, n) __PECC_M64(__builtin_ia32_psrldqi128_byteshift(__PECC_AB64(b, a), n))

#endif
