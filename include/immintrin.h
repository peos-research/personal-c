/* immintrin.h: pecc's intrinsics (pecc, "TV.
   Vectors in C"): SSE to SSE4.2 (the headers it includes), and of AVX,
   AVX2 and FMA what pixel and crypto loops use. The 256-bit ones are
   usable in a function with target("avx2") (target("avx") for the
   floating point ones, target("fma") for FMA) or under -mavx2; pecc
   refuses those that are one instruction elsewhere, while those written
   as vector operations (_mm256_add_epi32, ...) are two SSE2 halves there.
   The baseline is SSE2: call an AVX2 function only after checking the CPU
   (__builtin_cpu_supports("avx2"), target_clones). AVX-512
   has no intrinsics here (.S files have its instructions). */
#ifndef _PECC_IMMINTRIN_H
#define _PECC_IMMINTRIN_H

#include <nmmintrin.h>
#include <wmmintrin.h>

typedef float __m256 __attribute__((__vector_size__(32), __may_alias__));
typedef double __m256d __attribute__((__vector_size__(32), __may_alias__));
typedef long long __m256i __attribute__((__vector_size__(32), __may_alias__));
typedef float __m256_u __attribute__((__vector_size__(32), __may_alias__, __aligned__(1)));
typedef double __m256d_u __attribute__((__vector_size__(32), __may_alias__, __aligned__(1)));
typedef long long __m256i_u __attribute__((__vector_size__(32), __may_alias__, __aligned__(1)));
typedef float __v8sf __attribute__((__vector_size__(32)));
typedef double __v4df __attribute__((__vector_size__(32)));
typedef long long __v4di __attribute__((__vector_size__(32)));
typedef unsigned long long __v4du __attribute__((__vector_size__(32)));
typedef int __v8si __attribute__((__vector_size__(32)));
typedef unsigned int __v8su __attribute__((__vector_size__(32)));
typedef short __v16hi __attribute__((__vector_size__(32)));
typedef unsigned short __v16hu __attribute__((__vector_size__(32)));
typedef char __v32qi __attribute__((__vector_size__(32)));
typedef signed char __v32qs __attribute__((__vector_size__(32)));
typedef unsigned char __v32qu __attribute__((__vector_size__(32)));

#define __PECC_I256(a) ((__m256i)(a))
#define __PECC_PS256(a) ((__v8sf)(__m256)(a))
#define __PECC_PD256(a) ((__v4df)(__m256d)(a))
#define __PECC_DI256(a) ((__v4di)(__m256i)(a))
#define __PECC_DU256(a) ((__v4du)(__m256i)(a))
#define __PECC_SI256(a) ((__v8si)(__m256i)(a))
#define __PECC_SU256(a) ((__v8su)(__m256i)(a))
#define __PECC_HI256(a) ((__v16hi)(__m256i)(a))
#define __PECC_HU256(a) ((__v16hu)(__m256i)(a))
#define __PECC_QS256(a) ((__v32qs)(__m256i)(a))
#define __PECC_QU256(a) ((__v32qu)(__m256i)(a))

/* ---- AVX: setting, loads, stores, casts --------------------------------- */
#define _mm256_setzero_si256() ((__m256i)__builtin_ia32_pecc_zero256())
#define _mm256_setzero_ps() ((__m256)__builtin_ia32_pecc_zero256())
#define _mm256_setzero_pd() ((__m256d)__builtin_ia32_pecc_zero256())
#define _mm256_undefined_si256() _mm256_setzero_si256()
#define _mm256_undefined_ps() _mm256_setzero_ps()
#define _mm256_undefined_pd() _mm256_setzero_pd()
#define _mm256_set1_epi8(a) ((__m256i)__builtin_ia32_pecc_splat_v32qi(a))
#define _mm256_set1_epi16(a) ((__m256i)__builtin_ia32_pecc_splat_v16hi(a))
#define _mm256_set1_epi32(a) ((__m256i)__builtin_ia32_pecc_splat_v8si(a))
#define _mm256_set1_epi64x(a) ((__m256i)__builtin_ia32_pecc_splat_v4di(a))
#define _mm256_set1_ps(a) ((__m256)__builtin_ia32_pecc_splat_v8sf(a))
#define _mm256_set1_pd(a) ((__m256d)__builtin_ia32_pecc_splat_v4df(a))
#define _mm256_set_epi64x(d, c, b, a) ((__m256i)(__v4di){ (a), (b), (c), (d) })
#define _mm256_setr_epi64x(a, b, c, d) ((__m256i)(__v4di){ (a), (b), (c), (d) })
#define _mm256_set_epi32(h, g, f, e, d, c, b, a) \
    ((__m256i)(__v8si){ (a), (b), (c), (d), (e), (f), (g), (h) })
#define _mm256_setr_epi32(a, b, c, d, e, f, g, h) \
    ((__m256i)(__v8si){ (a), (b), (c), (d), (e), (f), (g), (h) })
#define _mm256_set_epi16(p, o, n, m, l, k, j, i, h, g, f, e, d, c, b, a) \
    ((__m256i)(__v16hi){ (a), (b), (c), (d), (e), (f), (g), (h), \
                         (i), (j), (k), (l), (m), (n), (o), (p) })
#define _mm256_setr_epi16(a, b, c, d, e, f, g, h, i, j, k, l, m, n, o, p) \
    ((__m256i)(__v16hi){ (a), (b), (c), (d), (e), (f), (g), (h), \
                         (i), (j), (k), (l), (m), (n), (o), (p) })
#define _mm256_set_epi8(b31, b30, b29, b28, b27, b26, b25, b24, b23, b22, b21, b20, b19, b18, b17, \
                        b16, b15, b14, b13, b12, b11, b10, b9, b8, b7, b6, b5, b4, b3, b2, b1, b0) \
    ((__m256i)(__v32qi){ (b0), (b1), (b2), (b3), (b4), (b5), (b6), (b7), (b8), (b9), (b10), \
                         (b11), (b12), (b13), (b14), (b15), (b16), (b17), (b18), (b19), (b20), \
                         (b21), (b22), (b23), (b24), (b25), (b26), (b27), (b28), (b29), (b30), (b31) })
#define _mm256_setr_epi8(b0, b1, b2, b3, b4, b5, b6, b7, b8, b9, b10, b11, b12, b13, b14, b15, \
                         b16, b17, b18, b19, b20, b21, b22, b23, b24, b25, b26, b27, b28, b29, b30, b31) \
    ((__m256i)(__v32qi){ (b0), (b1), (b2), (b3), (b4), (b5), (b6), (b7), (b8), (b9), (b10), \
                         (b11), (b12), (b13), (b14), (b15), (b16), (b17), (b18), (b19), (b20), \
                         (b21), (b22), (b23), (b24), (b25), (b26), (b27), (b28), (b29), (b30), (b31) })
#define _mm256_set_ps(h, g, f, e, d, c, b, a) ((__m256)(__v8sf){ (a), (b), (c), (d), (e), (f), (g), (h) })
#define _mm256_setr_ps(a, b, c, d, e, f, g, h) ((__m256)(__v8sf){ (a), (b), (c), (d), (e), (f), (g), (h) })
#define _mm256_set_pd(d, c, b, a) ((__m256d)(__v4df){ (a), (b), (c), (d) })
#define _mm256_setr_pd(a, b, c, d) ((__m256d)(__v4df){ (a), (b), (c), (d) })
#define _mm256_set_m128i(hi, lo) _mm256_inserti128_si256(_mm256_castsi128_si256(lo), hi, 1)
#define _mm256_setr_m128i(lo, hi) _mm256_set_m128i(hi, lo)
#define _mm256_set_m128(hi, lo) _mm256_insertf128_ps(_mm256_castps128_ps256(lo), hi, 1)
#define _mm256_setr_m128(lo, hi) _mm256_set_m128(hi, lo)

#define _mm256_loadu_si256(p) (*(const __m256i_u *)(p))
#define _mm256_load_si256(p) _mm256_loadu_si256(p)
#define _mm256_lddqu_si256(p) _mm256_loadu_si256(p)
#define _mm256_storeu_si256(p, a) ((void)(*(__m256i_u *)(p) = __PECC_I256(a)))
#define _mm256_store_si256(p, a) _mm256_storeu_si256(p, a)
#define _mm256_stream_si256(p, a) _mm256_storeu_si256(p, a)
#define _mm256_loadu_ps(p) ((__m256)*(const __m256_u *)(p))
#define _mm256_load_ps(p) _mm256_loadu_ps(p)
#define _mm256_storeu_ps(p, a) ((void)(*(__m256_u *)(p) = (__m256)(a)))
#define _mm256_store_ps(p, a) _mm256_storeu_ps(p, a)
#define _mm256_loadu_pd(p) ((__m256d)*(const __m256d_u *)(p))
#define _mm256_load_pd(p) _mm256_loadu_pd(p)
#define _mm256_storeu_pd(p, a) ((void)(*(__m256d_u *)(p) = (__m256d)(a)))
#define _mm256_store_pd(p, a) _mm256_storeu_pd(p, a)
#define _mm256_loadu2_m128i(hp, lp) _mm256_set_m128i(_mm_loadu_si128(hp), _mm_loadu_si128(lp))
#define _mm256_storeu2_m128i(hp, lp, a) ((void)(_mm_storeu_si128(lp, _mm256_castsi256_si128(a)), \
    _mm_storeu_si128(hp, _mm256_extracti128_si256(a, 1))))

/* casts: the same bits; to 256 bits the upper half undefined (zext: zero) */
#define _mm256_castsi256_si128(a) ((__m128i)__builtin_ia32_pecc_lo128(a))
#define _mm256_castps256_ps128(a) ((__m128)__builtin_ia32_pecc_lo128(a))
#define _mm256_castpd256_pd128(a) ((__m128d)__builtin_ia32_pecc_lo128(a))
#define _mm256_castsi128_si256(a) ((__m256i)__builtin_ia32_pecc_any256(a))
#define _mm256_castps128_ps256(a) ((__m256)__builtin_ia32_pecc_any256(a))
#define _mm256_castpd128_pd256(a) ((__m256d)__builtin_ia32_pecc_any256(a))
#define _mm256_zextsi128_si256(a) ((__m256i)__builtin_ia32_pecc_zext256(a))
#define _mm256_zextps128_ps256(a) ((__m256)__builtin_ia32_pecc_zext256(a))
#define _mm256_zextpd128_pd256(a) ((__m256d)__builtin_ia32_pecc_zext256(a))
#define _mm256_castsi256_ps(a) ((__m256)(a))
#define _mm256_castsi256_pd(a) ((__m256d)(a))
#define _mm256_castps_si256(a) ((__m256i)(a))
#define _mm256_castps_pd(a) ((__m256d)(a))
#define _mm256_castpd_si256(a) ((__m256i)(a))
#define _mm256_castpd_ps(a) ((__m256)(a))

/* ---- AVX: floating point ----------------------------------------------- */
#define _mm256_add_ps(a, b) ((__m256)(__PECC_PS256(a) + __PECC_PS256(b)))
#define _mm256_sub_ps(a, b) ((__m256)(__PECC_PS256(a) - __PECC_PS256(b)))
#define _mm256_mul_ps(a, b) ((__m256)(__PECC_PS256(a) * __PECC_PS256(b)))
#define _mm256_div_ps(a, b) ((__m256)(__PECC_PS256(a) / __PECC_PS256(b)))
#define _mm256_add_pd(a, b) ((__m256d)(__PECC_PD256(a) + __PECC_PD256(b)))
#define _mm256_sub_pd(a, b) ((__m256d)(__PECC_PD256(a) - __PECC_PD256(b)))
#define _mm256_mul_pd(a, b) ((__m256d)(__PECC_PD256(a) * __PECC_PD256(b)))
#define _mm256_div_pd(a, b) ((__m256d)(__PECC_PD256(a) / __PECC_PD256(b)))
#define _mm256_addsub_ps(a, b) ((__m256)__builtin_ia32_addsubps256(a, b))
#define _mm256_addsub_pd(a, b) ((__m256d)__builtin_ia32_addsubpd256(a, b))
#define _mm256_hadd_ps(a, b) ((__m256)__builtin_ia32_haddps256(a, b))
#define _mm256_hadd_pd(a, b) ((__m256d)__builtin_ia32_haddpd256(a, b))
#define _mm256_hsub_ps(a, b) ((__m256)__builtin_ia32_hsubps256(a, b))
#define _mm256_hsub_pd(a, b) ((__m256d)__builtin_ia32_hsubpd256(a, b))
#define _mm256_and_ps(a, b) ((__m256)__builtin_ia32_andps256(a, b))
#define _mm256_andnot_ps(a, b) ((__m256)__builtin_ia32_andnps256(a, b))
#define _mm256_or_ps(a, b) ((__m256)__builtin_ia32_orps256(a, b))
#define _mm256_xor_ps(a, b) ((__m256)__builtin_ia32_xorps256(a, b))
#define _mm256_and_pd(a, b) ((__m256d)__builtin_ia32_andpd256(a, b))
#define _mm256_andnot_pd(a, b) ((__m256d)__builtin_ia32_andnpd256(a, b))
#define _mm256_or_pd(a, b) ((__m256d)__builtin_ia32_orpd256(a, b))
#define _mm256_xor_pd(a, b) ((__m256d)__builtin_ia32_xorpd256(a, b))
#define _mm256_min_ps(a, b) ((__m256)__builtin_ia32_minps256(a, b))
#define _mm256_max_ps(a, b) ((__m256)__builtin_ia32_maxps256(a, b))
#define _mm256_min_pd(a, b) ((__m256d)__builtin_ia32_minpd256(a, b))
#define _mm256_max_pd(a, b) ((__m256d)__builtin_ia32_maxpd256(a, b))
#define _mm256_sqrt_ps(a) ((__m256)__builtin_ia32_sqrtps256(a))
#define _mm256_sqrt_pd(a) ((__m256d)__builtin_ia32_sqrtpd256(a))
#define _mm256_rcp_ps(a) ((__m256)__builtin_ia32_rcpps256(a))
#define _mm256_rsqrt_ps(a) ((__m256)__builtin_ia32_rsqrtps256(a))
#define _mm256_round_ps(a, m) ((__m256)__builtin_ia32_roundps256(a, m))
#define _mm256_round_pd(a, m) ((__m256d)__builtin_ia32_roundpd256(a, m))
#define _mm256_floor_ps(a) _mm256_round_ps(a, _MM_FROUND_FLOOR)
#define _mm256_ceil_ps(a) _mm256_round_ps(a, _MM_FROUND_CEIL)
#define _mm256_floor_pd(a) _mm256_round_pd(a, _MM_FROUND_FLOOR)
#define _mm256_ceil_pd(a) _mm256_round_pd(a, _MM_FROUND_CEIL)
#define _mm256_dp_ps(a, b, i) ((__m256)__builtin_ia32_dpps256(a, b, i))
#define _mm256_shuffle_ps(a, b, i) ((__m256)__builtin_ia32_shufps256(a, b, i))
#define _mm256_shuffle_pd(a, b, i) ((__m256d)__builtin_ia32_shufpd256(a, b, i))
#define _mm256_unpacklo_ps(a, b) ((__m256)__builtin_ia32_unpcklps256(a, b))
#define _mm256_unpackhi_ps(a, b) ((__m256)__builtin_ia32_unpckhps256(a, b))
#define _mm256_unpacklo_pd(a, b) ((__m256d)__builtin_ia32_unpcklpd256(a, b))
#define _mm256_unpackhi_pd(a, b) ((__m256d)__builtin_ia32_unpckhpd256(a, b))
#define _mm256_blend_ps(a, b, i) ((__m256)__builtin_ia32_blendps256(a, b, i))
#define _mm256_blend_pd(a, b, i) ((__m256d)__builtin_ia32_blendpd256(a, b, i))
#define _mm256_blendv_ps(a, b, m) ((__m256)__builtin_ia32_blendvps256(a, b, m))
#define _mm256_blendv_pd(a, b, m) ((__m256d)__builtin_ia32_blendvpd256(a, b, m))
#define _mm256_permute_ps(a, i) ((__m256)__builtin_ia32_vpermilps256(a, i))
#define _mm256_permute_pd(a, i) ((__m256d)__builtin_ia32_vpermilpd256(a, i))
#define _mm_permute_ps(a, i) ((__m128)__builtin_ia32_vpermilps(a, i))
#define _mm_permute_pd(a, i) ((__m128d)__builtin_ia32_vpermilpd(a, i))
#define _mm256_permute2f128_ps(a, b, i) ((__m256)__builtin_ia32_vperm2f128_ps256(a, b, i))
#define _mm256_permute2f128_pd(a, b, i) ((__m256d)__builtin_ia32_vperm2f128_ps256(a, b, i))
#define _mm256_permute2f128_si256(a, b, i) ((__m256i)__builtin_ia32_vperm2f128_ps256(a, b, i))
#define _mm256_extractf128_ps(a, i) ((__m128)__builtin_ia32_vextractf128_ps256(a, i))
#define _mm256_extractf128_pd(a, i) ((__m128d)__builtin_ia32_vextractf128_ps256(a, i))
#define _mm256_extractf128_si256(a, i) ((__m128i)__builtin_ia32_vextractf128_ps256(a, i))
#define _mm256_insertf128_ps(a, b, i) ((__m256)__builtin_ia32_vinsertf128_ps256(a, b, i))
#define _mm256_insertf128_pd(a, b, i) ((__m256d)__builtin_ia32_vinsertf128_ps256(a, b, i))
#define _mm256_insertf128_si256(a, b, i) ((__m256i)__builtin_ia32_vinsertf128_ps256(a, b, i))
#define _mm256_movehdup_ps(a) ((__m256)__builtin_ia32_movshdup256(a))
#define _mm256_moveldup_ps(a) ((__m256)__builtin_ia32_movsldup256(a))
#define _mm256_movedup_pd(a) ((__m256d)__builtin_ia32_movddup256(a))
#define _mm256_movemask_ps(a) __builtin_ia32_movmskps256(a)
#define _mm256_movemask_pd(a) __builtin_ia32_movmskpd256(a)
/* masked loads: only the elements whose mask has its top bit set are read
   (the others are 0, and their memory may be absent) */
#define _mm_maskload_ps(p, m) ((__m128)__builtin_ia32_maskloadps((void *)(p), m))
#define _mm_maskload_pd(p, m) ((__m128d)__builtin_ia32_maskloadpd((void *)(p), m))
#define _mm256_maskload_ps(p, m) ((__m256)__builtin_ia32_maskloadps256((void *)(p), m))
#define _mm256_maskload_pd(p, m) ((__m256d)__builtin_ia32_maskloadpd256((void *)(p), m))
#define _mm256_cvtepi32_ps(a) ((__m256)__builtin_ia32_cvtdq2ps256(a))
#define _mm256_cvtps_epi32(a) ((__m256i)__builtin_ia32_cvtps2dq256(a))
#define _mm256_cvttps_epi32(a) ((__m256i)__builtin_ia32_cvttps2dq256(a))
#define _mm256_cvtepi32_pd(a) ((__m256d)__builtin_ia32_cvtdq2pd256(a))
#define _mm256_cvtpd_epi32(a) ((__m128i)__builtin_ia32_cvtpd2dq256(a))
#define _mm256_cvttpd_epi32(a) ((__m128i)__builtin_ia32_cvttpd2dq256(a))
#define _mm256_cvtps_pd(a) ((__m256d)__builtin_ia32_cvtps2pd256(a))
#define _mm256_cvtpd_ps(a) ((__m128)__builtin_ia32_cvtpd2ps256(a))
#define _mm256_cvtss_f32(a) (__PECC_PS256(a)[0])
#define _mm256_cvtsd_f64(a) (__PECC_PD256(a)[0])
#define _mm256_cvtsi256_si32(a) (__PECC_SI256(a)[0])

/* comparisons: the 32 predicates */
#define _CMP_EQ_OQ 0x00
#define _CMP_LT_OS 0x01
#define _CMP_LE_OS 0x02
#define _CMP_UNORD_Q 0x03
#define _CMP_NEQ_UQ 0x04
#define _CMP_NLT_US 0x05
#define _CMP_NLE_US 0x06
#define _CMP_ORD_Q 0x07
#define _CMP_EQ_UQ 0x08
#define _CMP_NGE_US 0x09
#define _CMP_NGT_US 0x0a
#define _CMP_FALSE_OQ 0x0b
#define _CMP_NEQ_OQ 0x0c
#define _CMP_GE_OS 0x0d
#define _CMP_GT_OS 0x0e
#define _CMP_TRUE_UQ 0x0f
#define _CMP_EQ_OS 0x10
#define _CMP_LT_OQ 0x11
#define _CMP_LE_OQ 0x12
#define _CMP_UNORD_S 0x13
#define _CMP_NEQ_US 0x14
#define _CMP_NLT_UQ 0x15
#define _CMP_NLE_UQ 0x16
#define _CMP_ORD_S 0x17
#define _CMP_EQ_US 0x18
#define _CMP_NGE_UQ 0x19
#define _CMP_NGT_UQ 0x1a
#define _CMP_FALSE_OS 0x1b
#define _CMP_NEQ_OS 0x1c
#define _CMP_GE_OQ 0x1d
#define _CMP_GT_OQ 0x1e
#define _CMP_TRUE_US 0x1f
#define _mm256_cmp_ps(a, b, p) ((__m256)__builtin_ia32_cmpps256(a, b, p))
#define _mm256_cmp_pd(a, b, p) ((__m256d)__builtin_ia32_cmppd256(a, b, p))
#define _mm_cmp_ps(a, b, p) ((__m128)__builtin_ia32_cmpps(a, b, p))
#define _mm_cmp_pd(a, b, p) ((__m128d)__builtin_ia32_cmppd(a, b, p))

#define _mm256_testz_si256(a, b) __builtin_ia32_ptestz256(a, b)
#define _mm256_testc_si256(a, b) __builtin_ia32_ptestc256(a, b)
#define _mm256_testnzc_si256(a, b) __builtin_ia32_ptestnzc256(a, b)
#define _mm256_zeroupper() __builtin_ia32_vzeroupper()
#define _mm256_zeroall() __builtin_ia32_vzeroall()

/* ---- AVX2: integers ------------------------------------------------------ */
#define _mm256_add_epi8(a, b) ((__m256i)(__PECC_QU256(a) + __PECC_QU256(b)))
#define _mm256_add_epi16(a, b) ((__m256i)(__PECC_HU256(a) + __PECC_HU256(b)))
#define _mm256_add_epi32(a, b) ((__m256i)(__PECC_SU256(a) + __PECC_SU256(b)))
#define _mm256_add_epi64(a, b) ((__m256i)(__PECC_DU256(a) + __PECC_DU256(b)))
#define _mm256_sub_epi8(a, b) ((__m256i)(__PECC_QU256(a) - __PECC_QU256(b)))
#define _mm256_sub_epi16(a, b) ((__m256i)(__PECC_HU256(a) - __PECC_HU256(b)))
#define _mm256_sub_epi32(a, b) ((__m256i)(__PECC_SU256(a) - __PECC_SU256(b)))
#define _mm256_sub_epi64(a, b) ((__m256i)(__PECC_DU256(a) - __PECC_DU256(b)))
#define _mm256_adds_epi8(a, b) ((__m256i)__builtin_ia32_paddsb256(a, b))
#define _mm256_adds_epi16(a, b) ((__m256i)__builtin_ia32_paddsw256(a, b))
#define _mm256_adds_epu8(a, b) ((__m256i)__builtin_ia32_paddusb256(a, b))
#define _mm256_adds_epu16(a, b) ((__m256i)__builtin_ia32_paddusw256(a, b))
#define _mm256_subs_epi8(a, b) ((__m256i)__builtin_ia32_psubsb256(a, b))
#define _mm256_subs_epi16(a, b) ((__m256i)__builtin_ia32_psubsw256(a, b))
#define _mm256_subs_epu8(a, b) ((__m256i)__builtin_ia32_psubusb256(a, b))
#define _mm256_subs_epu16(a, b) ((__m256i)__builtin_ia32_psubusw256(a, b))
#define _mm256_mullo_epi16(a, b) ((__m256i)(__PECC_HU256(a) * __PECC_HU256(b)))
#define _mm256_mullo_epi32(a, b) ((__m256i)(__PECC_SU256(a) * __PECC_SU256(b)))
#define _mm256_mulhi_epi16(a, b) ((__m256i)__builtin_ia32_pmulhw256(a, b))
#define _mm256_mulhi_epu16(a, b) ((__m256i)__builtin_ia32_pmulhuw256(a, b))
#define _mm256_mulhrs_epi16(a, b) ((__m256i)__builtin_ia32_pmulhrsw256(a, b))
#define _mm256_mul_epu32(a, b) ((__m256i)__builtin_ia32_pmuludq256(a, b))
#define _mm256_mul_epi32(a, b) ((__m256i)__builtin_ia32_pmuldq256(a, b))
#define _mm256_madd_epi16(a, b) ((__m256i)__builtin_ia32_pmaddwd256(a, b))
#define _mm256_maddubs_epi16(a, b) ((__m256i)__builtin_ia32_pmaddubsw256(a, b))
#define _mm256_avg_epu8(a, b) ((__m256i)__builtin_ia32_pavgb256(a, b))
#define _mm256_avg_epu16(a, b) ((__m256i)__builtin_ia32_pavgw256(a, b))
#define _mm256_sad_epu8(a, b) ((__m256i)__builtin_ia32_psadbw256(a, b))
#define _mm256_mpsadbw_epu8(a, b, i) ((__m256i)__builtin_ia32_mpsadbw256(a, b, i))
#define _mm256_max_epi8(a, b) ((__m256i)__builtin_ia32_pmaxsb256(a, b))
#define _mm256_max_epi16(a, b) ((__m256i)__builtin_ia32_pmaxsw256(a, b))
#define _mm256_max_epi32(a, b) ((__m256i)__builtin_ia32_pmaxsd256(a, b))
#define _mm256_max_epu8(a, b) ((__m256i)__builtin_ia32_pmaxub256(a, b))
#define _mm256_max_epu16(a, b) ((__m256i)__builtin_ia32_pmaxuw256(a, b))
#define _mm256_max_epu32(a, b) ((__m256i)__builtin_ia32_pmaxud256(a, b))
#define _mm256_min_epi8(a, b) ((__m256i)__builtin_ia32_pminsb256(a, b))
#define _mm256_min_epi16(a, b) ((__m256i)__builtin_ia32_pminsw256(a, b))
#define _mm256_min_epi32(a, b) ((__m256i)__builtin_ia32_pminsd256(a, b))
#define _mm256_min_epu8(a, b) ((__m256i)__builtin_ia32_pminub256(a, b))
#define _mm256_min_epu16(a, b) ((__m256i)__builtin_ia32_pminuw256(a, b))
#define _mm256_min_epu32(a, b) ((__m256i)__builtin_ia32_pminud256(a, b))
#define _mm256_abs_epi8(a) ((__m256i)__builtin_ia32_pabsb256(a))
#define _mm256_abs_epi16(a) ((__m256i)__builtin_ia32_pabsw256(a))
#define _mm256_abs_epi32(a) ((__m256i)__builtin_ia32_pabsd256(a))
#define _mm256_sign_epi8(a, b) ((__m256i)__builtin_ia32_psignb256(a, b))
#define _mm256_sign_epi16(a, b) ((__m256i)__builtin_ia32_psignw256(a, b))
#define _mm256_sign_epi32(a, b) ((__m256i)__builtin_ia32_psignd256(a, b))
#define _mm256_hadd_epi16(a, b) ((__m256i)__builtin_ia32_phaddw256(a, b))
#define _mm256_hadd_epi32(a, b) ((__m256i)__builtin_ia32_phaddd256(a, b))
#define _mm256_hadds_epi16(a, b) ((__m256i)__builtin_ia32_phaddsw256(a, b))
#define _mm256_hsub_epi16(a, b) ((__m256i)__builtin_ia32_phsubw256(a, b))
#define _mm256_hsub_epi32(a, b) ((__m256i)__builtin_ia32_phsubd256(a, b))
#define _mm256_hsubs_epi16(a, b) ((__m256i)__builtin_ia32_phsubsw256(a, b))

#define _mm256_and_si256(a, b) ((__m256i)(__PECC_DU256(a) & __PECC_DU256(b)))
#define _mm256_or_si256(a, b) ((__m256i)(__PECC_DU256(a) | __PECC_DU256(b)))
#define _mm256_xor_si256(a, b) ((__m256i)(__PECC_DU256(a) ^ __PECC_DU256(b)))
#define _mm256_andnot_si256(a, b) ((__m256i)__builtin_ia32_pandn256(a, b))

#define _mm256_slli_epi16(a, n) ((__m256i)(__PECC_HU256(a) << (int)(n)))
#define _mm256_slli_epi32(a, n) ((__m256i)(__PECC_SU256(a) << (int)(n)))
#define _mm256_slli_epi64(a, n) ((__m256i)(__PECC_DU256(a) << (int)(n)))
#define _mm256_srli_epi16(a, n) ((__m256i)(__PECC_HU256(a) >> (int)(n)))
#define _mm256_srli_epi32(a, n) ((__m256i)(__PECC_SU256(a) >> (int)(n)))
#define _mm256_srli_epi64(a, n) ((__m256i)(__PECC_DU256(a) >> (int)(n)))
#define _mm256_srai_epi16(a, n) ((__m256i)(__PECC_HI256(a) >> (int)(n)))
#define _mm256_srai_epi32(a, n) ((__m256i)(__PECC_SI256(a) >> (int)(n)))
#define _mm256_sll_epi16(a, c) ((__m256i)__builtin_ia32_psllw256(a, c))
#define _mm256_sll_epi32(a, c) ((__m256i)__builtin_ia32_pslld256(a, c))
#define _mm256_sll_epi64(a, c) ((__m256i)__builtin_ia32_psllq256(a, c))
#define _mm256_srl_epi16(a, c) ((__m256i)__builtin_ia32_psrlw256(a, c))
#define _mm256_srl_epi32(a, c) ((__m256i)__builtin_ia32_psrld256(a, c))
#define _mm256_srl_epi64(a, c) ((__m256i)__builtin_ia32_psrlq256(a, c))
#define _mm256_sra_epi16(a, c) ((__m256i)__builtin_ia32_psraw256(a, c))
#define _mm256_sra_epi32(a, c) ((__m256i)__builtin_ia32_psrad256(a, c))
#define _mm256_sllv_epi32(a, c) ((__m256i)__builtin_ia32_psllv8si(a, c))
#define _mm256_sllv_epi64(a, c) ((__m256i)__builtin_ia32_psllv4di(a, c))
#define _mm256_srlv_epi32(a, c) ((__m256i)__builtin_ia32_psrlv8si(a, c))
#define _mm256_srlv_epi64(a, c) ((__m256i)__builtin_ia32_psrlv4di(a, c))
#define _mm256_srav_epi32(a, c) ((__m256i)__builtin_ia32_psrav8si(a, c))
#define _mm_sllv_epi32(a, c) ((__m128i)__builtin_ia32_psllv4si(a, c))
#define _mm_sllv_epi64(a, c) ((__m128i)__builtin_ia32_psllv2di(a, c))
#define _mm_srlv_epi32(a, c) ((__m128i)__builtin_ia32_psrlv4si(a, c))
#define _mm_srlv_epi64(a, c) ((__m128i)__builtin_ia32_psrlv2di(a, c))
#define _mm_srav_epi32(a, c) ((__m128i)__builtin_ia32_psrav4si(a, c))
#define _mm256_slli_si256(a, n) ((__m256i)__builtin_ia32_pslldqi256_byteshift(a, n))
#define _mm256_srli_si256(a, n) ((__m256i)__builtin_ia32_psrldqi256_byteshift(a, n))
#define _mm256_bslli_epi128(a, n) _mm256_slli_si256(a, n)
#define _mm256_bsrli_epi128(a, n) _mm256_srli_si256(a, n)

#define _mm256_cmpeq_epi8(a, b) ((__m256i)(__PECC_QS256(a) == __PECC_QS256(b)))
#define _mm256_cmpeq_epi16(a, b) ((__m256i)(__PECC_HI256(a) == __PECC_HI256(b)))
#define _mm256_cmpeq_epi32(a, b) ((__m256i)(__PECC_SI256(a) == __PECC_SI256(b)))
#define _mm256_cmpeq_epi64(a, b) ((__m256i)(__PECC_DI256(a) == __PECC_DI256(b)))
#define _mm256_cmpgt_epi8(a, b) ((__m256i)(__PECC_QS256(a) > __PECC_QS256(b)))
#define _mm256_cmpgt_epi16(a, b) ((__m256i)(__PECC_HI256(a) > __PECC_HI256(b)))
#define _mm256_cmpgt_epi32(a, b) ((__m256i)(__PECC_SI256(a) > __PECC_SI256(b)))
#define _mm256_cmpgt_epi64(a, b) ((__m256i)(__PECC_DI256(a) > __PECC_DI256(b)))

/* packs, unpacks, shuffles: within each 128-bit half, as the instructions */
#define _mm256_packs_epi16(a, b) ((__m256i)__builtin_ia32_packsswb256(a, b))
#define _mm256_packs_epi32(a, b) ((__m256i)__builtin_ia32_packssdw256(a, b))
#define _mm256_packus_epi16(a, b) ((__m256i)__builtin_ia32_packuswb256(a, b))
#define _mm256_packus_epi32(a, b) ((__m256i)__builtin_ia32_packusdw256(a, b))
#define _mm256_unpacklo_epi8(a, b) ((__m256i)__builtin_ia32_punpcklbw256(a, b))
#define _mm256_unpacklo_epi16(a, b) ((__m256i)__builtin_ia32_punpcklwd256(a, b))
#define _mm256_unpacklo_epi32(a, b) ((__m256i)__builtin_ia32_punpckldq256(a, b))
#define _mm256_unpacklo_epi64(a, b) ((__m256i)__builtin_ia32_punpcklqdq256(a, b))
#define _mm256_unpackhi_epi8(a, b) ((__m256i)__builtin_ia32_punpckhbw256(a, b))
#define _mm256_unpackhi_epi16(a, b) ((__m256i)__builtin_ia32_punpckhwd256(a, b))
#define _mm256_unpackhi_epi32(a, b) ((__m256i)__builtin_ia32_punpckhdq256(a, b))
#define _mm256_unpackhi_epi64(a, b) ((__m256i)__builtin_ia32_punpckhqdq256(a, b))
#define _mm256_shuffle_epi8(a, b) ((__m256i)__builtin_ia32_pshufb256(a, b))
#define _mm256_shuffle_epi32(a, i) ((__m256i)__builtin_ia32_pshufd256(a, i))
#define _mm256_shufflelo_epi16(a, i) ((__m256i)__builtin_ia32_pshuflw256(a, i))
#define _mm256_shufflehi_epi16(a, i) ((__m256i)__builtin_ia32_pshufhw256(a, i))
#define _mm256_alignr_epi8(a, b, n) ((__m256i)__builtin_ia32_palignr256(a, b, (n) * 8))
#define _mm256_blend_epi16(a, b, i) ((__m256i)__builtin_ia32_pblendw256(a, b, i))
#define _mm256_blend_epi32(a, b, i) ((__m256i)__builtin_ia32_pblendd256(a, b, i))
#define _mm_blend_epi32(a, b, i) ((__m128i)__builtin_ia32_pblendd128(a, b, i))
#define _mm256_blendv_epi8(a, b, m) ((__m256i)__builtin_ia32_pblendvb256(a, b, m))
#define _mm256_movemask_epi8(a) __builtin_ia32_pmovmskb256(a)
#define _mm_maskload_epi32(p, m) ((__m128i)__builtin_ia32_maskloadd((void *)(p), m))
#define _mm_maskload_epi64(p, m) ((__m128i)__builtin_ia32_maskloadq((void *)(p), m))
#define _mm256_maskload_epi32(p, m) ((__m256i)__builtin_ia32_maskloadd256((void *)(p), m))
#define _mm256_maskload_epi64(p, m) ((__m256i)__builtin_ia32_maskloadq256((void *)(p), m))
/* across the halves */
#define _mm256_permute4x64_epi64(a, i) ((__m256i)__builtin_ia32_permdi256(a, i))
#define _mm256_permute4x64_pd(a, i) ((__m256d)__builtin_ia32_permdf256(a, i))
#define _mm256_permutevar8x32_epi32(a, i) ((__m256i)__builtin_ia32_permvarsi256(a, i))
#define _mm256_permutevar8x32_ps(a, i) ((__m256)__builtin_ia32_permvarsf256(a, i))
#define _mm256_permute2x128_si256(a, b, i) ((__m256i)__builtin_ia32_permti256(a, b, i))
#define _mm256_extracti128_si256(a, i) ((__m128i)__builtin_ia32_extract128i256(a, i))
#define _mm256_inserti128_si256(a, b, i) ((__m256i)__builtin_ia32_insert128i256(a, b, i))
#define _mm256_broadcastb_epi8(a) ((__m256i)__builtin_ia32_pbroadcastb256(a))
#define _mm256_broadcastw_epi16(a) ((__m256i)__builtin_ia32_pbroadcastw256(a))
#define _mm256_broadcastd_epi32(a) ((__m256i)__builtin_ia32_pbroadcastd256(a))
#define _mm256_broadcastq_epi64(a) ((__m256i)__builtin_ia32_pbroadcastq256(a))
#define _mm_broadcastb_epi8(a) ((__m128i)__builtin_ia32_pbroadcastb128(a))
#define _mm_broadcastw_epi16(a) ((__m128i)__builtin_ia32_pbroadcastw128(a))
#define _mm_broadcastd_epi32(a) ((__m128i)__builtin_ia32_pbroadcastd128(a))
#define _mm_broadcastq_epi64(a) ((__m128i)__builtin_ia32_pbroadcastq128(a))
#define _mm256_broadcastss_ps(a) ((__m256)__builtin_ia32_vbroadcastss_ps256(a))
#define _mm256_broadcastsd_pd(a) ((__m256d)__builtin_ia32_vbroadcastsd_pd256(a))
#define _mm_broadcastss_ps(a) ((__m128)__builtin_ia32_vbroadcastss_ps(a))
#define _mm256_broadcastsi128_si256(a) ((__m256i)__builtin_ia32_pecc_bcast128(a))
#define _mm_broadcastsi128_si256(a) _mm256_broadcastsi128_si256(a)
/* vbroadcastf128: the 16 bytes at p in both halves */
#define _mm256_broadcast_pd(p) ((__m256d)_mm256_broadcastsi128_si256(*(const __m128i_u *)(p)))
#define _mm256_broadcast_ps(p) ((__m256)_mm256_broadcastsi128_si256(*(const __m128i_u *)(p)))
#define _mm256_cvtepi8_epi16(a) ((__m256i)__builtin_ia32_pmovsxbw256(a))
#define _mm256_cvtepi8_epi32(a) ((__m256i)__builtin_ia32_pmovsxbd256(a))
#define _mm256_cvtepi8_epi64(a) ((__m256i)__builtin_ia32_pmovsxbq256(a))
#define _mm256_cvtepi16_epi32(a) ((__m256i)__builtin_ia32_pmovsxwd256(a))
#define _mm256_cvtepi16_epi64(a) ((__m256i)__builtin_ia32_pmovsxwq256(a))
#define _mm256_cvtepi32_epi64(a) ((__m256i)__builtin_ia32_pmovsxdq256(a))
#define _mm256_cvtepu8_epi16(a) ((__m256i)__builtin_ia32_pmovzxbw256(a))
#define _mm256_cvtepu8_epi32(a) ((__m256i)__builtin_ia32_pmovzxbd256(a))
#define _mm256_cvtepu8_epi64(a) ((__m256i)__builtin_ia32_pmovzxbq256(a))
#define _mm256_cvtepu16_epi32(a) ((__m256i)__builtin_ia32_pmovzxwd256(a))
#define _mm256_cvtepu16_epi64(a) ((__m256i)__builtin_ia32_pmovzxwq256(a))
#define _mm256_cvtepu32_epi64(a) ((__m256i)__builtin_ia32_pmovzxdq256(a))
#define _mm256_extract_epi8(a, i) ((int)(unsigned char)__PECC_QS256(a)[(i) & 31])
#define _mm256_extract_epi16(a, i) ((int)(unsigned short)__PECC_HI256(a)[(i) & 15])
#define _mm256_extract_epi32(a, i) (__PECC_SI256(a)[(i) & 7])
#define _mm256_extract_epi64(a, i) (__PECC_DI256(a)[(i) & 3])

/* ---- FMA ------------------------------------------------------------------ */
#define _mm_fmadd_ps(a, b, c) ((__m128)__builtin_ia32_vfmaddps(a, b, c))
#define _mm_fmadd_pd(a, b, c) ((__m128d)__builtin_ia32_vfmaddpd(a, b, c))
#define _mm256_fmadd_ps(a, b, c) ((__m256)__builtin_ia32_vfmaddps256(a, b, c))
#define _mm256_fmadd_pd(a, b, c) ((__m256d)__builtin_ia32_vfmaddpd256(a, b, c))
#define _mm_fmsub_ps(a, b, c) ((__m128)__builtin_ia32_vfmsubps(a, b, c))
#define _mm_fmsub_pd(a, b, c) ((__m128d)__builtin_ia32_vfmsubpd(a, b, c))
#define _mm256_fmsub_ps(a, b, c) ((__m256)__builtin_ia32_vfmsubps256(a, b, c))
#define _mm256_fmsub_pd(a, b, c) ((__m256d)__builtin_ia32_vfmsubpd256(a, b, c))
#define _mm_fnmadd_ps(a, b, c) ((__m128)__builtin_ia32_vfnmaddps(a, b, c))
#define _mm_fnmadd_pd(a, b, c) ((__m128d)__builtin_ia32_vfnmaddpd(a, b, c))
#define _mm256_fnmadd_ps(a, b, c) ((__m256)__builtin_ia32_vfnmaddps256(a, b, c))
#define _mm256_fnmadd_pd(a, b, c) ((__m256d)__builtin_ia32_vfnmaddpd256(a, b, c))
#define _mm_fnmsub_ps(a, b, c) ((__m128)__builtin_ia32_vfnmsubps(a, b, c))
#define _mm_fnmsub_pd(a, b, c) ((__m128d)__builtin_ia32_vfnmsubpd(a, b, c))
#define _mm256_fnmsub_ps(a, b, c) ((__m256)__builtin_ia32_vfnmsubps256(a, b, c))
#define _mm256_fnmsub_pd(a, b, c) ((__m256d)__builtin_ia32_vfnmsubpd256(a, b, c))
#define _mm_fmadd_ss(a, b, c) ((__m128)__builtin_ia32_vfmaddss3(a, b, c))
#define _mm_fmadd_sd(a, b, c) ((__m128d)__builtin_ia32_vfmaddsd3(a, b, c))
#define _mm_fmsub_ss(a, b, c) ((__m128)__builtin_ia32_vfmsubss3(a, b, c))
#define _mm_fmsub_sd(a, b, c) ((__m128d)__builtin_ia32_vfmsubsd3(a, b, c))

#endif
