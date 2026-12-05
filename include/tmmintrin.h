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

#endif
