/* gfniintrin.h: Galois fields, and AES and carry-less products of 256 and
   512 bits (GFNI, VAES, VPCLMULQDQ). The masked ones and those of 512 bits
   need AVX-512 (avx512fintrin.h) as well, the others not. */
#ifndef _PECC_IMMINTRIN_H
#error "include <immintrin.h>"
#endif
#ifndef _PECC_GFNIINTRIN_H
#define _PECC_GFNIINTRIN_H

/* ---- Galois fields, AES, carry-less products ------------------------------ */
#define _mm512_gf2p8mul_epi8(a, b) ((__m512i)__builtin_ia32_vgf2p8mulb_v64qi_mask(a, b, __PECC_Z512, -1))
#define _mm512_mask_gf2p8mul_epi8(w, k, a, b) ((__m512i)__builtin_ia32_vgf2p8mulb_v64qi_mask(a, b, w, k))
#define _mm512_maskz_gf2p8mul_epi8(k, a, b) ((__m512i)__builtin_ia32_vgf2p8mulb_v64qi_mask(a, b, __PECC_Z512, k))
#define _mm256_gf2p8mul_epi8(a, b) ((__m256i)__builtin_ia32_vgf2p8mulb_v32qi(a, b))
#define _mm256_mask_gf2p8mul_epi8(w, k, a, b) ((__m256i)__builtin_ia32_vgf2p8mulb_v32qi_mask(a, b, w, k))
#define _mm256_maskz_gf2p8mul_epi8(k, a, b) ((__m256i)__builtin_ia32_vgf2p8mulb_v32qi_mask(a, b, __PECC_Z256, k))
#define _mm_gf2p8mul_epi8(a, b) ((__m128i)__builtin_ia32_vgf2p8mulb_v16qi(a, b))
#define _mm_mask_gf2p8mul_epi8(w, k, a, b) ((__m128i)__builtin_ia32_vgf2p8mulb_v16qi_mask(a, b, w, k))
#define _mm_maskz_gf2p8mul_epi8(k, a, b) ((__m128i)__builtin_ia32_vgf2p8mulb_v16qi_mask(a, b, __PECC_Z128, k))
#define _mm512_gf2p8affine_epi64_epi8(a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineqb_v64qi_mask(a, b, i, __PECC_Z512, -1))
#define _mm512_mask_gf2p8affine_epi64_epi8(w, k, a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineqb_v64qi_mask(a, b, i, w, k))
#define _mm512_maskz_gf2p8affine_epi64_epi8(k, a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineqb_v64qi_mask(a, b, i, __PECC_Z512, k))
#define _mm256_gf2p8affine_epi64_epi8(a, b, i) ((__m256i)__builtin_ia32_vgf2p8affineqb_v32qi(a, b, i))
#define _mm256_mask_gf2p8affine_epi64_epi8(w, k, a, b, i) \
    ((__m256i)__builtin_ia32_vgf2p8affineqb_v32qi_mask(a, b, i, w, k))
#define _mm256_maskz_gf2p8affine_epi64_epi8(k, a, b, i) \
    ((__m256i)__builtin_ia32_vgf2p8affineqb_v32qi_mask(a, b, i, __PECC_Z256, k))
#define _mm_gf2p8affine_epi64_epi8(a, b, i) ((__m128i)__builtin_ia32_vgf2p8affineqb_v16qi(a, b, i))
#define _mm_mask_gf2p8affine_epi64_epi8(w, k, a, b, i) \
    ((__m128i)__builtin_ia32_vgf2p8affineqb_v16qi_mask(a, b, i, w, k))
#define _mm_maskz_gf2p8affine_epi64_epi8(k, a, b, i) \
    ((__m128i)__builtin_ia32_vgf2p8affineqb_v16qi_mask(a, b, i, __PECC_Z128, k))
#define _mm512_gf2p8affineinv_epi64_epi8(a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineinvqb_v64qi_mask(a, b, i, __PECC_Z512, -1))
#define _mm512_mask_gf2p8affineinv_epi64_epi8(w, k, a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineinvqb_v64qi_mask(a, b, i, w, k))
#define _mm512_maskz_gf2p8affineinv_epi64_epi8(k, a, b, i) \
    ((__m512i)__builtin_ia32_vgf2p8affineinvqb_v64qi_mask(a, b, i, __PECC_Z512, k))
#define _mm256_gf2p8affineinv_epi64_epi8(a, b, i) ((__m256i)__builtin_ia32_vgf2p8affineinvqb_v32qi(a, b, i))
#define _mm256_mask_gf2p8affineinv_epi64_epi8(w, k, a, b, i) \
    ((__m256i)__builtin_ia32_vgf2p8affineinvqb_v32qi_mask(a, b, i, w, k))
#define _mm256_maskz_gf2p8affineinv_epi64_epi8(k, a, b, i) \
    ((__m256i)__builtin_ia32_vgf2p8affineinvqb_v32qi_mask(a, b, i, __PECC_Z256, k))
#define _mm_gf2p8affineinv_epi64_epi8(a, b, i) ((__m128i)__builtin_ia32_vgf2p8affineinvqb_v16qi(a, b, i))
#define _mm_mask_gf2p8affineinv_epi64_epi8(w, k, a, b, i) \
    ((__m128i)__builtin_ia32_vgf2p8affineinvqb_v16qi_mask(a, b, i, w, k))
#define _mm_maskz_gf2p8affineinv_epi64_epi8(k, a, b, i) \
    ((__m128i)__builtin_ia32_vgf2p8affineinvqb_v16qi_mask(a, b, i, __PECC_Z128, k))
#define _mm512_aesenc_epi128(a, b) ((__m512i)__builtin_ia32_vaesenc_v64qi(a, b))
#define _mm256_aesenc_epi128(a, b) ((__m256i)__builtin_ia32_vaesenc_v32qi(a, b))
#define _mm512_aesenclast_epi128(a, b) ((__m512i)__builtin_ia32_vaesenclast_v64qi(a, b))
#define _mm256_aesenclast_epi128(a, b) ((__m256i)__builtin_ia32_vaesenclast_v32qi(a, b))
#define _mm512_aesdec_epi128(a, b) ((__m512i)__builtin_ia32_vaesdec_v64qi(a, b))
#define _mm256_aesdec_epi128(a, b) ((__m256i)__builtin_ia32_vaesdec_v32qi(a, b))
#define _mm512_aesdeclast_epi128(a, b) ((__m512i)__builtin_ia32_vaesdeclast_v64qi(a, b))
#define _mm256_aesdeclast_epi128(a, b) ((__m256i)__builtin_ia32_vaesdeclast_v32qi(a, b))
#define _mm512_clmulepi64_epi128(a, b, i) ((__m512i)__builtin_ia32_vpclmulqdq_v8di(a, b, i))
#define _mm256_clmulepi64_epi128(a, b, i) ((__m256i)__builtin_ia32_vpclmulqdq_v4di(a, b, i))

#endif
