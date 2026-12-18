/* smmintrin.h: SSE4.1 intrinsics, pecc's (pecc,
   "TV. Vectors in C"). Usable in a function with target("sse4.1") (or a
   wider target, or -msse4.1); pecc refuses them elsewhere, but for those
   written as vector operations (_mm_mullo_epi32, _mm_cmpeq_epi64), which
   are SSE2 sequences outside such a function. SSE4.2's are here too, as
   in gcc's header: the string compares (_mm_cmpistri ..., target
   "sse4.2"). */
#ifndef _PECC_SMMINTRIN_H
#define _PECC_SMMINTRIN_H

#include <tmmintrin.h>

#define _MM_FROUND_TO_NEAREST_INT 0x00
#define _MM_FROUND_TO_NEG_INF 0x01
#define _MM_FROUND_TO_POS_INF 0x02
#define _MM_FROUND_TO_ZERO 0x03
#define _MM_FROUND_CUR_DIRECTION 0x04
#define _MM_FROUND_RAISE_EXC 0x00
#define _MM_FROUND_NO_EXC 0x08
#define _MM_FROUND_NINT (_MM_FROUND_TO_NEAREST_INT | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_FLOOR (_MM_FROUND_TO_NEG_INF | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_CEIL (_MM_FROUND_TO_POS_INF | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_TRUNC (_MM_FROUND_TO_ZERO | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_RINT (_MM_FROUND_CUR_DIRECTION | _MM_FROUND_RAISE_EXC)
#define _MM_FROUND_NEARBYINT (_MM_FROUND_CUR_DIRECTION | _MM_FROUND_NO_EXC)

/* blends */
#define _mm_blend_epi16(a, b, i) ((__m128i)__builtin_ia32_pblendw128(a, b, i))
#define _mm_blend_ps(a, b, i) ((__m128)__builtin_ia32_blendps(a, b, i))
#define _mm_blend_pd(a, b, i) ((__m128d)__builtin_ia32_blendpd(a, b, i))
#define _mm_blendv_epi8(a, b, m) ((__m128i)__builtin_ia32_pblendvb128(a, b, m))
#define _mm_blendv_ps(a, b, m) ((__m128)__builtin_ia32_blendvps(a, b, m))
#define _mm_blendv_pd(a, b, m) ((__m128d)__builtin_ia32_blendvpd(a, b, m))

/* integer arithmetic */
#define _mm_mullo_epi32(a, b) ((__m128i)(__PECC_SU(a) * __PECC_SU(b)))
#define _mm_mul_epi32(a, b) ((__m128i)__builtin_ia32_pmuldq128(a, b))
#define _mm_min_epi8(a, b) ((__m128i)__builtin_ia32_pminsb128(a, b))
#define _mm_min_epi32(a, b) ((__m128i)__builtin_ia32_pminsd128(a, b))
#define _mm_min_epu16(a, b) ((__m128i)__builtin_ia32_pminuw128(a, b))
#define _mm_min_epu32(a, b) ((__m128i)__builtin_ia32_pminud128(a, b))
#define _mm_max_epi8(a, b) ((__m128i)__builtin_ia32_pmaxsb128(a, b))
#define _mm_max_epi32(a, b) ((__m128i)__builtin_ia32_pmaxsd128(a, b))
#define _mm_max_epu16(a, b) ((__m128i)__builtin_ia32_pmaxuw128(a, b))
#define _mm_max_epu32(a, b) ((__m128i)__builtin_ia32_pmaxud128(a, b))
#define _mm_packus_epi32(a, b) ((__m128i)__builtin_ia32_packusdw128(a, b))
#define _mm_cmpeq_epi64(a, b) ((__m128i)(__PECC_DI(a) == __PECC_DI(b)))
#define _mm_minpos_epu16(a) ((__m128i)__builtin_ia32_phminposuw128(a))
#define _mm_mpsadbw_epu8(a, b, i) ((__m128i)__builtin_ia32_mpsadbw128(a, b, i))

/* widening */
#define _mm_cvtepi8_epi16(a) ((__m128i)__builtin_ia32_pmovsxbw128(a))
#define _mm_cvtepi8_epi32(a) ((__m128i)__builtin_ia32_pmovsxbd128(a))
#define _mm_cvtepi8_epi64(a) ((__m128i)__builtin_ia32_pmovsxbq128(a))
#define _mm_cvtepi16_epi32(a) ((__m128i)__builtin_ia32_pmovsxwd128(a))
#define _mm_cvtepi16_epi64(a) ((__m128i)__builtin_ia32_pmovsxwq128(a))
#define _mm_cvtepi32_epi64(a) ((__m128i)__builtin_ia32_pmovsxdq128(a))
#define _mm_cvtepu8_epi16(a) ((__m128i)__builtin_ia32_pmovzxbw128(a))
#define _mm_cvtepu8_epi32(a) ((__m128i)__builtin_ia32_pmovzxbd128(a))
#define _mm_cvtepu8_epi64(a) ((__m128i)__builtin_ia32_pmovzxbq128(a))
#define _mm_cvtepu16_epi32(a) ((__m128i)__builtin_ia32_pmovzxwd128(a))
#define _mm_cvtepu16_epi64(a) ((__m128i)__builtin_ia32_pmovzxwq128(a))
#define _mm_cvtepu32_epi64(a) ((__m128i)__builtin_ia32_pmovzxdq128(a))

/* elements */
#define _mm_extract_epi8(a, i) __builtin_ia32_vec_ext_v16qi(a, i)
#define _mm_extract_epi32(a, i) __builtin_ia32_vec_ext_v4si(a, i)
#define _mm_extract_epi64(a, i) __builtin_ia32_vec_ext_v2di(a, i)
#define _mm_extract_ps(a, i) ((int)((__v4si)(__m128)(a))[(i) & 3])
#define _mm_insert_epi8(a, x, i) ((__m128i)__builtin_ia32_vec_set_v16qi(a, x, i))
#define _mm_insert_epi32(a, x, i) ((__m128i)__builtin_ia32_vec_set_v4si(a, x, i))
#define _mm_insert_epi64(a, x, i) ((__m128i)__builtin_ia32_vec_set_v2di(a, x, i))
#define _mm_insert_ps(a, b, i) ((__m128)__builtin_ia32_insertps128(a, b, i))
#define _MM_MK_INSERTPS_NDX(s, d, m) (((s) << 6) | ((d) << 4) | (m))
/* the float of element n assigned to d; element n alone in element 0 */
#define _MM_EXTRACT_FLOAT(d, s, n) { (d) = ((__v4sf)(__m128)(s))[(n) & 3]; }
#define _MM_PICK_OUT_PS(x, n) _mm_insert_ps(_mm_setzero_ps(), x, _MM_MK_INSERTPS_NDX((n), 0, 0x0e))

/* tests */
#define _mm_testz_si128(a, b) __builtin_ia32_ptestz128(a, b)
#define _mm_testc_si128(a, b) __builtin_ia32_ptestc128(a, b)
#define _mm_testnzc_si128(a, b) __builtin_ia32_ptestnzc128(a, b)
#define _mm_test_all_zeros(m, v) _mm_testz_si128(m, v)
#define _mm_test_all_ones(v) _mm_testc_si128(v, _mm_cmpeq_epi32(v, v))
#define _mm_test_mix_ones_zeros(m, v) _mm_testnzc_si128(m, v)

/* rounding, dot products */
#define _mm_round_ps(a, m) ((__m128)__builtin_ia32_roundps(a, m))
#define _mm_round_pd(a, m) ((__m128d)__builtin_ia32_roundpd(a, m))
#define _mm_round_ss(a, b, m) ((__m128)__builtin_ia32_roundss(a, b, m))
#define _mm_round_sd(a, b, m) ((__m128d)__builtin_ia32_roundsd(a, b, m))
#define _mm_floor_ps(a) _mm_round_ps(a, _MM_FROUND_FLOOR)
#define _mm_floor_pd(a) _mm_round_pd(a, _MM_FROUND_FLOOR)
#define _mm_ceil_ps(a) _mm_round_ps(a, _MM_FROUND_CEIL)
#define _mm_ceil_pd(a) _mm_round_pd(a, _MM_FROUND_CEIL)
#define _mm_floor_ss(a, b) _mm_round_ss(a, b, _MM_FROUND_FLOOR)
#define _mm_floor_sd(a, b) _mm_round_sd(a, b, _MM_FROUND_FLOOR)
#define _mm_ceil_ss(a, b) _mm_round_ss(a, b, _MM_FROUND_CEIL)
#define _mm_ceil_sd(a, b) _mm_round_sd(a, b, _MM_FROUND_CEIL)
#define _mm_dp_ps(a, b, i) ((__m128)__builtin_ia32_dpps(a, b, i))
#define _mm_dp_pd(a, b, i) ((__m128d)__builtin_ia32_dppd(a, b, i))

#define _mm_stream_load_si128(p) _mm_loadu_si128(p)

/* SSE4.2's string compares (target("sse4.2")): of a and b, 16 bytes or 8
   words, up to the first zero element (cmpistr*) or the length given
   (cmpestr*, la and lb); the index (ecx), the mask (xmm0) or a flag of
   one pcmpistri or pcmpestri */
#define _SIDD_UBYTE_OPS 0x00
#define _SIDD_UWORD_OPS 0x01
#define _SIDD_SBYTE_OPS 0x02
#define _SIDD_SWORD_OPS 0x03
#define _SIDD_CMP_EQUAL_ANY 0x00
#define _SIDD_CMP_RANGES 0x04
#define _SIDD_CMP_EQUAL_EACH 0x08
#define _SIDD_CMP_EQUAL_ORDERED 0x0c
#define _SIDD_POSITIVE_POLARITY 0x00
#define _SIDD_NEGATIVE_POLARITY 0x10
#define _SIDD_MASKED_POSITIVE_POLARITY 0x20
#define _SIDD_MASKED_NEGATIVE_POLARITY 0x30
#define _SIDD_LEAST_SIGNIFICANT 0x00
#define _SIDD_MOST_SIGNIFICANT 0x40
#define _SIDD_BIT_MASK 0x00
#define _SIDD_UNIT_MASK 0x40
#define _mm_cmpistri(a, b, m) __builtin_ia32_pcmpistri128(a, b, m)
#define _mm_cmpistrm(a, b, m) ((__m128i)__builtin_ia32_pcmpistrm128(a, b, m))
#define _mm_cmpistra(a, b, m) __builtin_ia32_pcmpistria128(a, b, m)
#define _mm_cmpistrc(a, b, m) __builtin_ia32_pcmpistric128(a, b, m)
#define _mm_cmpistro(a, b, m) __builtin_ia32_pcmpistrio128(a, b, m)
#define _mm_cmpistrs(a, b, m) __builtin_ia32_pcmpistris128(a, b, m)
#define _mm_cmpistrz(a, b, m) __builtin_ia32_pcmpistriz128(a, b, m)
#define _mm_cmpestri(a, la, b, lb, m) __builtin_ia32_pcmpestri128(a, la, b, lb, m)
#define _mm_cmpestrm(a, la, b, lb, m) ((__m128i)__builtin_ia32_pcmpestrm128(a, la, b, lb, m))
#define _mm_cmpestra(a, la, b, lb, m) __builtin_ia32_pcmpestria128(a, la, b, lb, m)
#define _mm_cmpestrc(a, la, b, lb, m) __builtin_ia32_pcmpestric128(a, la, b, lb, m)
#define _mm_cmpestro(a, la, b, lb, m) __builtin_ia32_pcmpestrio128(a, la, b, lb, m)
#define _mm_cmpestrs(a, la, b, lb, m) __builtin_ia32_pcmpestris128(a, la, b, lb, m)
#define _mm_cmpestrz(a, la, b, lb, m) __builtin_ia32_pcmpestriz128(a, la, b, lb, m)

#endif
