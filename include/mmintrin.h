/* mmintrin.h: MMX intrinsics, pecc's (pecc, "TV. Vectors in C").
   As GCC has them on x86-64 (__MMX_WITH_SSE__): __m64 is an 8-byte
   vector, passed and returned in an xmm register, and each operation is
   SSE2's on the low 8 bytes of one; no %mm register is used, so
   _mm_empty() is nothing. A macro over the vector operators, or over the
   128-bit instruction on the 8 bytes taken as 16 (pecc_w64: the upper
   half what the register holds, which a lane's result never depends on;
   pecc_zx64: zero) and its low 8 bytes taken back (pecc_lo64). */
#ifndef _PECC_MMINTRIN_H
#define _PECC_MMINTRIN_H

#ifndef __x86_64__
#error "mmintrin.h: x86_64 only"
#endif

typedef int __m64 __attribute__((__vector_size__(8), __may_alias__));
typedef int __m64_u __attribute__((__vector_size__(8), __may_alias__, __aligned__(1)));
typedef int __v2si __attribute__((__vector_size__(8)));
typedef short __v4hi __attribute__((__vector_size__(8)));
typedef char __v8qi __attribute__((__vector_size__(8)));
typedef long long __v1di __attribute__((__vector_size__(8)));
typedef float __v2sf __attribute__((__vector_size__(8)));
typedef signed char __pecc_v8qs __attribute__((__vector_size__(8)));
typedef unsigned char __pecc_v8qu __attribute__((__vector_size__(8)));
typedef unsigned short __pecc_v4hu __attribute__((__vector_size__(8)));
typedef unsigned int __pecc_v2su __attribute__((__vector_size__(8)));
typedef unsigned long long __pecc_v1du __attribute__((__vector_size__(8)));

/* an 8-byte argument as 16 bytes, and a 16-byte result's low 8 */
#define __PECC_W64(a) __builtin_ia32_pecc_w64((__m64)(a))
#define __PECC_Z64(a) __builtin_ia32_pecc_zx64((__m64)(a))
#define __PECC_M64(x) ((__m64)__builtin_ia32_pecc_lo64(x))
/* the two arguments' 8 bytes side by side: a's low, b's high */
#define __PECC_AB64(a, b) __builtin_ia32_punpcklqdq128(__PECC_W64(a), __PECC_W64(b))
#define __PECC_QS64(a) ((__pecc_v8qs)(__m64)(a))
#define __PECC_QU64(a) ((__pecc_v8qu)(__m64)(a))
#define __PECC_HI64(a) ((__v4hi)(__m64)(a))
#define __PECC_HU64(a) ((__pecc_v4hu)(__m64)(a))
#define __PECC_SI64(a) ((__v2si)(__m64)(a))
#define __PECC_SU64(a) ((__pecc_v2su)(__m64)(a))
#define __PECC_DI64(a) ((__v1di)(__m64)(a))
#define __PECC_DU64(a) ((__pecc_v1du)(__m64)(a))

#define _mm_empty() ((void)0)
#define _m_empty() _mm_empty()

/* to and from the general registers */
#define _mm_cvtsi32_si64(i) ((__m64)(__v2si){ (int)(i), 0 })
#define _m_from_int(i) _mm_cvtsi32_si64(i)
#define _mm_cvtsi64_m64(i) ((__m64)(__v1di){ (long long)(i) })
#define _m_from_int64(i) _mm_cvtsi64_m64(i)
#define _mm_cvtsi64x_si64(i) _mm_cvtsi64_m64(i)
#define _mm_set_pi64x(i) _mm_cvtsi64_m64(i)
#define _mm_cvtsi64_si32(m) (__PECC_SI64(m)[0])
#define _m_to_int(m) _mm_cvtsi64_si32(m)
#define _mm_cvtm64_si64(m) (__PECC_DI64(m)[0])
#define _m_to_int64(m) _mm_cvtm64_si64(m)
#define _mm_cvtsi64_si64x(m) _mm_cvtm64_si64(m)

/* setting */
#define _mm_setzero_si64() ((__m64)(__v2si){ 0, 0 })
#define _mm_set_pi32(i1, i0) ((__m64)(__v2si){ (i0), (i1) })
#define _mm_set_pi16(w3, w2, w1, w0) ((__m64)(__v4hi){ (w0), (w1), (w2), (w3) })
#define _mm_set_pi8(b7, b6, b5, b4, b3, b2, b1, b0) \
    ((__m64)(__v8qi){ (b0), (b1), (b2), (b3), (b4), (b5), (b6), (b7) })
#define _mm_setr_pi32(i0, i1) ((__m64)(__v2si){ (i0), (i1) })
#define _mm_setr_pi16(w0, w1, w2, w3) ((__m64)(__v4hi){ (w0), (w1), (w2), (w3) })
#define _mm_setr_pi8(b0, b1, b2, b3, b4, b5, b6, b7) \
    ((__m64)(__v8qi){ (b0), (b1), (b2), (b3), (b4), (b5), (b6), (b7) })
#define _mm_set1_pi32(i) ((__m64)((__v2si){ 0, 0 } + (int)(i)))
#define _mm_set1_pi16(w) ((__m64)((__v4hi){ 0, 0, 0, 0 } + (short)(w)))
#define _mm_set1_pi8(b) ((__m64)((__v8qi){ 0, 0, 0, 0, 0, 0, 0, 0 } + (char)(b)))

/* packs (a's elements low, b's high) and unpacks */
#define _mm_packs_pi16(a, b) __PECC_M64(__builtin_ia32_packsswb128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _m_packsswb(a, b) _mm_packs_pi16(a, b)
#define _mm_packs_pi32(a, b) __PECC_M64(__builtin_ia32_packssdw128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _m_packssdw(a, b) _mm_packs_pi32(a, b)
#define _mm_packs_pu16(a, b) __PECC_M64(__builtin_ia32_packuswb128(__PECC_AB64(a, b), __PECC_AB64(a, b)))
#define _m_packuswb(a, b) _mm_packs_pu16(a, b)
#define _mm_unpacklo_pi8(a, b) __PECC_M64(__builtin_ia32_punpcklbw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_punpcklbw(a, b) _mm_unpacklo_pi8(a, b)
#define _mm_unpacklo_pi16(a, b) __PECC_M64(__builtin_ia32_punpcklwd128(__PECC_W64(a), __PECC_W64(b)))
#define _m_punpcklwd(a, b) _mm_unpacklo_pi16(a, b)
#define _mm_unpacklo_pi32(a, b) __PECC_M64(__builtin_ia32_punpckldq128(__PECC_W64(a), __PECC_W64(b)))
#define _m_punpckldq(a, b) _mm_unpacklo_pi32(a, b)
/* (the high halves: the 16 bytes' interleave of the two, its upper 8) */
#define _mm_unpackhi_pi8(a, b) __PECC_M64(__builtin_ia32_psrldqi128_byteshift( \
    __builtin_ia32_punpcklbw128(__PECC_W64(a), __PECC_W64(b)), 8))
#define _m_punpckhbw(a, b) _mm_unpackhi_pi8(a, b)
#define _mm_unpackhi_pi16(a, b) __PECC_M64(__builtin_ia32_psrldqi128_byteshift( \
    __builtin_ia32_punpcklwd128(__PECC_W64(a), __PECC_W64(b)), 8))
#define _m_punpckhwd(a, b) _mm_unpackhi_pi16(a, b)
#define _mm_unpackhi_pi32(a, b) __PECC_M64(__builtin_ia32_psrldqi128_byteshift( \
    __builtin_ia32_punpckldq128(__PECC_W64(a), __PECC_W64(b)), 8))
#define _m_punpckhdq(a, b) _mm_unpackhi_pi32(a, b)

/* arithmetic: wrapping, saturating, multiplies */
#define _mm_add_pi8(a, b) ((__m64)(__PECC_QU64(a) + __PECC_QU64(b)))
#define _m_paddb(a, b) _mm_add_pi8(a, b)
#define _mm_add_pi16(a, b) ((__m64)(__PECC_HU64(a) + __PECC_HU64(b)))
#define _m_paddw(a, b) _mm_add_pi16(a, b)
#define _mm_add_pi32(a, b) ((__m64)(__PECC_SU64(a) + __PECC_SU64(b)))
#define _m_paddd(a, b) _mm_add_pi32(a, b)
#define _mm_add_si64(a, b) ((__m64)(__PECC_DU64(a) + __PECC_DU64(b)))
#define _mm_sub_pi8(a, b) ((__m64)(__PECC_QU64(a) - __PECC_QU64(b)))
#define _m_psubb(a, b) _mm_sub_pi8(a, b)
#define _mm_sub_pi16(a, b) ((__m64)(__PECC_HU64(a) - __PECC_HU64(b)))
#define _m_psubw(a, b) _mm_sub_pi16(a, b)
#define _mm_sub_pi32(a, b) ((__m64)(__PECC_SU64(a) - __PECC_SU64(b)))
#define _m_psubd(a, b) _mm_sub_pi32(a, b)
#define _mm_sub_si64(a, b) ((__m64)(__PECC_DU64(a) - __PECC_DU64(b)))
#define _mm_adds_pi8(a, b) __PECC_M64(__builtin_ia32_paddsb128(__PECC_W64(a), __PECC_W64(b)))
#define _m_paddsb(a, b) _mm_adds_pi8(a, b)
#define _mm_adds_pi16(a, b) __PECC_M64(__builtin_ia32_paddsw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_paddsw(a, b) _mm_adds_pi16(a, b)
#define _mm_adds_pu8(a, b) __PECC_M64(__builtin_ia32_paddusb128(__PECC_W64(a), __PECC_W64(b)))
#define _m_paddusb(a, b) _mm_adds_pu8(a, b)
#define _mm_adds_pu16(a, b) __PECC_M64(__builtin_ia32_paddusw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_paddusw(a, b) _mm_adds_pu16(a, b)
#define _mm_subs_pi8(a, b) __PECC_M64(__builtin_ia32_psubsb128(__PECC_W64(a), __PECC_W64(b)))
#define _m_psubsb(a, b) _mm_subs_pi8(a, b)
#define _mm_subs_pi16(a, b) __PECC_M64(__builtin_ia32_psubsw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_psubsw(a, b) _mm_subs_pi16(a, b)
#define _mm_subs_pu8(a, b) __PECC_M64(__builtin_ia32_psubusb128(__PECC_W64(a), __PECC_W64(b)))
#define _m_psubusb(a, b) _mm_subs_pu8(a, b)
#define _mm_subs_pu16(a, b) __PECC_M64(__builtin_ia32_psubusw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_psubusw(a, b) _mm_subs_pu16(a, b)
#define _mm_madd_pi16(a, b) __PECC_M64(__builtin_ia32_pmaddwd128(__PECC_W64(a), __PECC_W64(b)))
#define _m_pmaddwd(a, b) _mm_madd_pi16(a, b)
#define _mm_mulhi_pi16(a, b) __PECC_M64(__builtin_ia32_pmulhw128(__PECC_W64(a), __PECC_W64(b)))
#define _m_pmulhw(a, b) _mm_mulhi_pi16(a, b)
#define _mm_mullo_pi16(a, b) ((__m64)(__PECC_HU64(a) * __PECC_HU64(b)))
#define _m_pmullw(a, b) _mm_mullo_pi16(a, b)

/* shifts: by the low 64 bits of an __m64, by an int (a count past the
   element's bits gives 0, or the sign for the arithmetic ones) */
#define _mm_sll_pi16(a, c) __PECC_M64(__builtin_ia32_psllw128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psllw(a, c) _mm_sll_pi16(a, c)
#define _mm_sll_pi32(a, c) __PECC_M64(__builtin_ia32_pslld128(__PECC_W64(a), __PECC_W64(c)))
#define _m_pslld(a, c) _mm_sll_pi32(a, c)
#define _mm_sll_si64(a, c) __PECC_M64(__builtin_ia32_psllq128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psllq(a, c) _mm_sll_si64(a, c)
#define _mm_srl_pi16(a, c) __PECC_M64(__builtin_ia32_psrlw128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psrlw(a, c) _mm_srl_pi16(a, c)
#define _mm_srl_pi32(a, c) __PECC_M64(__builtin_ia32_psrld128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psrld(a, c) _mm_srl_pi32(a, c)
#define _mm_srl_si64(a, c) __PECC_M64(__builtin_ia32_psrlq128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psrlq(a, c) _mm_srl_si64(a, c)
#define _mm_sra_pi16(a, c) __PECC_M64(__builtin_ia32_psraw128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psraw(a, c) _mm_sra_pi16(a, c)
#define _mm_sra_pi32(a, c) __PECC_M64(__builtin_ia32_psrad128(__PECC_W64(a), __PECC_W64(c)))
#define _m_psrad(a, c) _mm_sra_pi32(a, c)
#define _mm_slli_pi16(a, n) ((__m64)(__PECC_HU64(a) << (int)(n)))
#define _m_psllwi(a, n) _mm_slli_pi16(a, n)
#define _mm_slli_pi32(a, n) ((__m64)(__PECC_SU64(a) << (int)(n)))
#define _m_pslldi(a, n) _mm_slli_pi32(a, n)
#define _mm_slli_si64(a, n) ((__m64)(__PECC_DU64(a) << (int)(n)))
#define _m_psllqi(a, n) _mm_slli_si64(a, n)
#define _mm_srli_pi16(a, n) ((__m64)(__PECC_HU64(a) >> (int)(n)))
#define _m_psrlwi(a, n) _mm_srli_pi16(a, n)
#define _mm_srli_pi32(a, n) ((__m64)(__PECC_SU64(a) >> (int)(n)))
#define _m_psrldi(a, n) _mm_srli_pi32(a, n)
#define _mm_srli_si64(a, n) ((__m64)(__PECC_DU64(a) >> (int)(n)))
#define _m_psrlqi(a, n) _mm_srli_si64(a, n)
#define _mm_srai_pi16(a, n) ((__m64)(__PECC_HI64(a) >> (int)(n)))
#define _m_psrawi(a, n) _mm_srai_pi16(a, n)
#define _mm_srai_pi32(a, n) ((__m64)(__PECC_SI64(a) >> (int)(n)))
#define _m_psradi(a, n) _mm_srai_pi32(a, n)

/* logic */
#define _mm_and_si64(a, b) ((__m64)(__PECC_DU64(a) & __PECC_DU64(b)))
#define _m_pand(a, b) _mm_and_si64(a, b)
#define _mm_andnot_si64(a, b) ((__m64)(~__PECC_DU64(a) & __PECC_DU64(b)))
#define _m_pandn(a, b) _mm_andnot_si64(a, b)
#define _mm_or_si64(a, b) ((__m64)(__PECC_DU64(a) | __PECC_DU64(b)))
#define _m_por(a, b) _mm_or_si64(a, b)
#define _mm_xor_si64(a, b) ((__m64)(__PECC_DU64(a) ^ __PECC_DU64(b)))
#define _m_pxor(a, b) _mm_xor_si64(a, b)

/* comparisons: all ones or zeros in each element */
#define _mm_cmpeq_pi8(a, b) ((__m64)(__PECC_QS64(a) == __PECC_QS64(b)))
#define _m_pcmpeqb(a, b) _mm_cmpeq_pi8(a, b)
#define _mm_cmpeq_pi16(a, b) ((__m64)(__PECC_HI64(a) == __PECC_HI64(b)))
#define _m_pcmpeqw(a, b) _mm_cmpeq_pi16(a, b)
#define _mm_cmpeq_pi32(a, b) ((__m64)(__PECC_SI64(a) == __PECC_SI64(b)))
#define _m_pcmpeqd(a, b) _mm_cmpeq_pi32(a, b)
#define _mm_cmpgt_pi8(a, b) ((__m64)(__PECC_QS64(a) > __PECC_QS64(b)))
#define _m_pcmpgtb(a, b) _mm_cmpgt_pi8(a, b)
#define _mm_cmpgt_pi16(a, b) ((__m64)(__PECC_HI64(a) > __PECC_HI64(b)))
#define _m_pcmpgtw(a, b) _mm_cmpgt_pi16(a, b)
#define _mm_cmpgt_pi32(a, b) ((__m64)(__PECC_SI64(a) > __PECC_SI64(b)))
#define _m_pcmpgtd(a, b) _mm_cmpgt_pi32(a, b)

#endif
