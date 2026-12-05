/* xmmintrin.h: SSE intrinsics, pecc's (pecc, "TV.
   Vectors in C"). The names and meanings are Intel's; each is a macro over
   GCC's vector extension or one of pecc's __builtin_ia32_* instructions, so
   that it is inline at any -O. Immediates are constant expressions. An
   argument is converted to the intrinsic's type as by a cast (a vector of
   the same size, bit for bit). Unaligned and aligned loads and stores are
   the same (pecc's vector moves are unaligned). */
#ifndef _PECC_XMMINTRIN_H
#define _PECC_XMMINTRIN_H

#ifndef __x86_64__
#error "xmmintrin.h: x86_64 only"
#endif

typedef float __m128 __attribute__((__vector_size__(16), __may_alias__));
typedef float __m128_u __attribute__((__vector_size__(16), __may_alias__, __aligned__(1)));
typedef float __v4sf __attribute__((__vector_size__(16)));
typedef int __v4si __attribute__((__vector_size__(16)));
typedef unsigned int __v4su __attribute__((__vector_size__(16)));
/* MMX's 8 bytes, for what names them (the pointer of _mm_loadh_pi and its kind; no MMX operations) */
typedef long long __m64 __attribute__((__may_alias__));

#define _MM_SHUFFLE(z, y, x, w) (((z) << 6) | ((y) << 4) | ((x) << 2) | (w))

#define _MM_HINT_ET0 7
#define _MM_HINT_ET1 6
#define _MM_HINT_T0 3
#define _MM_HINT_T1 2
#define _MM_HINT_T2 1
#define _MM_HINT_NTA 0

#define _MM_EXCEPT_MASK 0x003f
#define _MM_EXCEPT_INVALID 0x0001
#define _MM_EXCEPT_DENORM 0x0002
#define _MM_EXCEPT_DIV_ZERO 0x0004
#define _MM_EXCEPT_OVERFLOW 0x0008
#define _MM_EXCEPT_UNDERFLOW 0x0010
#define _MM_EXCEPT_INEXACT 0x0020
#define _MM_MASK_MASK 0x1f80
#define _MM_ROUND_MASK 0x6000
#define _MM_ROUND_NEAREST 0x0000
#define _MM_ROUND_DOWN 0x2000
#define _MM_ROUND_UP 0x4000
#define _MM_ROUND_TOWARD_ZERO 0x6000
#define _MM_FLUSH_ZERO_MASK 0x8000
#define _MM_FLUSH_ZERO_ON 0x8000
#define _MM_FLUSH_ZERO_OFF 0x0000

#define __PECC_PS(a) ((__v4sf)(__m128)(a))

/* setting */
#define _mm_setzero_ps() ((__m128)__builtin_ia32_pecc_zero128())
#define _mm_set1_ps(a) ((__m128)__builtin_ia32_pecc_splat_v4sf(a))
#define _mm_set_ps1(a) _mm_set1_ps(a)
#define _mm_set_ps(d, c, b, a) ((__m128)(__v4sf){ (a), (b), (c), (d) })
#define _mm_setr_ps(a, b, c, d) ((__m128)(__v4sf){ (a), (b), (c), (d) })
#define _mm_set_ss(a) ((__m128)(__v4sf){ (a), 0.0f, 0.0f, 0.0f })
#define _mm_undefined_ps() _mm_setzero_ps()

/* loads and stores */
#define _mm_loadu_ps(p) ((__m128)*(const __m128_u *)(p))
#define _mm_load_ps(p) _mm_loadu_ps(p)
#define _mm_load_ss(p) ((__m128)(__v4sf){ *(const float *)(p), 0.0f, 0.0f, 0.0f })
#define _mm_load1_ps(p) _mm_set1_ps(*(const float *)(p))
#define _mm_load_ps1(p) _mm_load1_ps(p)
#define _mm_loadr_ps(p) _mm_shuffle_ps(_mm_loadu_ps(p), _mm_loadu_ps(p), _MM_SHUFFLE(0, 1, 2, 3))
#define _mm_storeu_ps(p, a) ((void)(*(__m128_u *)(p) = (__m128)(a)))
#define _mm_store_ps(p, a) _mm_storeu_ps(p, a)
#define _mm_stream_ps(p, a) _mm_storeu_ps(p, a)
#define _mm_store_ss(p, a) ((void)(*(float *)(p) = __PECC_PS(a)[0]))
#define _mm_store1_ps(p, a) _mm_storeu_ps(p, _mm_shuffle_ps(a, a, 0))
#define _mm_store_ps1(p, a) _mm_store1_ps(p, a)
#define _mm_storer_ps(p, a) _mm_storeu_ps(p, _mm_shuffle_ps(a, a, _MM_SHUFFLE(0, 1, 2, 3)))
#define _mm_loadh_pi(a, p) ((__m128)__builtin_shufflevector(__PECC_PS(a), \
    (__v4sf)(__v2df){ *(const double *)(p), 0.0 }, 0, 1, 4, 5))
#define _mm_loadl_pi(a, p) ((__m128)__builtin_shufflevector(__PECC_PS(a), \
    (__v4sf)(__v2df){ *(const double *)(p), 0.0 }, 4, 5, 2, 3))
#define _mm_storeh_pi(p, a) ((void)(*(double *)(p) = ((__v2df)(__m128)(a))[1]))
#define _mm_storel_pi(p, a) ((void)(*(double *)(p) = ((__v2df)(__m128)(a))[0]))

/* arithmetic */
#define _mm_add_ps(a, b) ((__m128)(__PECC_PS(a) + __PECC_PS(b)))
#define _mm_sub_ps(a, b) ((__m128)(__PECC_PS(a) - __PECC_PS(b)))
#define _mm_mul_ps(a, b) ((__m128)(__PECC_PS(a) * __PECC_PS(b)))
#define _mm_div_ps(a, b) ((__m128)(__PECC_PS(a) / __PECC_PS(b)))
#define _mm_add_ss(a, b) ((__m128)__builtin_ia32_addss(a, b))
#define _mm_sub_ss(a, b) ((__m128)__builtin_ia32_subss(a, b))
#define _mm_mul_ss(a, b) ((__m128)__builtin_ia32_mulss(a, b))
#define _mm_div_ss(a, b) ((__m128)__builtin_ia32_divss(a, b))
#define _mm_sqrt_ps(a) ((__m128)__builtin_ia32_sqrtps(a))
#define _mm_sqrt_ss(a) ((__m128)__builtin_ia32_sqrtss(a))
#define _mm_rcp_ps(a) ((__m128)__builtin_ia32_rcpps(a))
#define _mm_rcp_ss(a) ((__m128)__builtin_ia32_rcpss(a))
#define _mm_rsqrt_ps(a) ((__m128)__builtin_ia32_rsqrtps(a))
#define _mm_rsqrt_ss(a) ((__m128)__builtin_ia32_rsqrtss(a))
#define _mm_min_ps(a, b) ((__m128)__builtin_ia32_minps(a, b))
#define _mm_max_ps(a, b) ((__m128)__builtin_ia32_maxps(a, b))
#define _mm_min_ss(a, b) ((__m128)__builtin_ia32_minss(a, b))
#define _mm_max_ss(a, b) ((__m128)__builtin_ia32_maxss(a, b))

/* logic */
#define _mm_and_ps(a, b) ((__m128)__builtin_ia32_andps(a, b))
#define _mm_andnot_ps(a, b) ((__m128)__builtin_ia32_andnps(a, b))
#define _mm_or_ps(a, b) ((__m128)__builtin_ia32_orps(a, b))
#define _mm_xor_ps(a, b) ((__m128)__builtin_ia32_xorps(a, b))

/* comparisons: all ones or zeros in each element */
#define _mm_cmpeq_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 0))
#define _mm_cmplt_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 1))
#define _mm_cmple_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 2))
#define _mm_cmpgt_ps(a, b) ((__m128)__builtin_ia32_cmpps(b, a, 1))
#define _mm_cmpge_ps(a, b) ((__m128)__builtin_ia32_cmpps(b, a, 2))
#define _mm_cmpunord_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 3))
#define _mm_cmpneq_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 4))
#define _mm_cmpnlt_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 5))
#define _mm_cmpnle_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 6))
#define _mm_cmpngt_ps(a, b) ((__m128)__builtin_ia32_cmpps(b, a, 5))
#define _mm_cmpnge_ps(a, b) ((__m128)__builtin_ia32_cmpps(b, a, 6))
#define _mm_cmpord_ps(a, b) ((__m128)__builtin_ia32_cmpps(a, b, 7))
#define _mm_cmpeq_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 0))
#define _mm_cmplt_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 1))
#define _mm_cmple_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 2))
#define _mm_cmpunord_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 3))
#define _mm_cmpneq_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 4))
#define _mm_cmpnlt_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 5))
#define _mm_cmpnle_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 6))
#define _mm_cmpord_ss(a, b) ((__m128)__builtin_ia32_cmpss(a, b, 7))
#define _mm_cmpgt_ss(a, b) ((__m128)__builtin_ia32_movss(a, __builtin_ia32_cmpss(b, a, 1)))
#define _mm_cmpge_ss(a, b) ((__m128)__builtin_ia32_movss(a, __builtin_ia32_cmpss(b, a, 2)))
#define _mm_comieq_ss(a, b) (__PECC_PS(a)[0] == __PECC_PS(b)[0])
#define _mm_comilt_ss(a, b) (__PECC_PS(a)[0] < __PECC_PS(b)[0])
#define _mm_comile_ss(a, b) (__PECC_PS(a)[0] <= __PECC_PS(b)[0])
#define _mm_comigt_ss(a, b) (__PECC_PS(a)[0] > __PECC_PS(b)[0])
#define _mm_comige_ss(a, b) (__PECC_PS(a)[0] >= __PECC_PS(b)[0])
#define _mm_comineq_ss(a, b) (__PECC_PS(a)[0] != __PECC_PS(b)[0])
#define _mm_ucomieq_ss(a, b) _mm_comieq_ss(a, b)
#define _mm_ucomilt_ss(a, b) _mm_comilt_ss(a, b)
#define _mm_ucomile_ss(a, b) _mm_comile_ss(a, b)
#define _mm_ucomigt_ss(a, b) _mm_comigt_ss(a, b)
#define _mm_ucomige_ss(a, b) _mm_comige_ss(a, b)
#define _mm_ucomineq_ss(a, b) _mm_comineq_ss(a, b)

/* shuffles */
#define _mm_shuffle_ps(a, b, i) ((__m128)__builtin_ia32_shufps(a, b, i))
#define _mm_unpacklo_ps(a, b) ((__m128)__builtin_ia32_unpcklps(a, b))
#define _mm_unpackhi_ps(a, b) ((__m128)__builtin_ia32_unpckhps(a, b))
#define _mm_movehl_ps(a, b) ((__m128)__builtin_ia32_movhlps(a, b))
#define _mm_movelh_ps(a, b) ((__m128)__builtin_ia32_movlhps(a, b))
#define _mm_move_ss(a, b) ((__m128)__builtin_ia32_movss(a, b))
#define _mm_movemask_ps(a) __builtin_ia32_movmskps(a)

/* conversions */
#define _mm_cvtss_f32(a) (__PECC_PS(a)[0])
#define _mm_cvtss_si32(a) __builtin_ia32_cvtss2si(a)
#define _mm_cvt_ss2si(a) _mm_cvtss_si32(a)
#define _mm_cvttss_si32(a) __builtin_ia32_cvttss2si(a)
#define _mm_cvtt_ss2si(a) _mm_cvttss_si32(a)
#define _mm_cvtss_si64(a) __builtin_ia32_cvtss2si64(a)
#define _mm_cvttss_si64(a) __builtin_ia32_cvttss2si64(a)
#define _mm_cvtsi32_ss(a, b) ((__m128)__builtin_ia32_cvtsi2ss(a, b))
#define _mm_cvt_si2ss(a, b) _mm_cvtsi32_ss(a, b)
#define _mm_cvtsi64_ss(a, b) ((__m128)__builtin_ia32_cvtsi642ss(a, b))

/* the control and status register */
#define _mm_getcsr() __extension__ ({ unsigned int __c; \
    __asm__ __volatile__("stmxcsr %0" : "=m"(__c)); __c; })
#define _mm_setcsr(c) __extension__ ({ unsigned int __c = (c); \
    __asm__ __volatile__("ldmxcsr %0" : : "m"(__c)); })
#define _MM_GET_EXCEPTION_STATE() (_mm_getcsr() & _MM_EXCEPT_MASK)
#define _MM_GET_EXCEPTION_MASK() (_mm_getcsr() & _MM_MASK_MASK)
#define _MM_GET_ROUNDING_MODE() (_mm_getcsr() & _MM_ROUND_MASK)
#define _MM_GET_FLUSH_ZERO_MODE() (_mm_getcsr() & _MM_FLUSH_ZERO_MASK)
#define _MM_SET_EXCEPTION_STATE(m) _mm_setcsr((_mm_getcsr() & ~_MM_EXCEPT_MASK) | (m))
#define _MM_SET_EXCEPTION_MASK(m) _mm_setcsr((_mm_getcsr() & ~_MM_MASK_MASK) | (m))
#define _MM_SET_ROUNDING_MODE(m) _mm_setcsr((_mm_getcsr() & ~_MM_ROUND_MASK) | (m))
#define _MM_SET_FLUSH_ZERO_MODE(m) _mm_setcsr((_mm_getcsr() & ~_MM_FLUSH_ZERO_MASK) | (m))

/* the rest: hints (prefetch is none), fences */
#define _mm_prefetch(p, i) ((void)(p), (void)(i))
#define _mm_sfence() __asm__ __volatile__("sfence" : : : "memory")

#define _MM_TRANSPOSE4_PS(r0, r1, r2, r3) do {                    \
        __m128 __t0 = _mm_unpacklo_ps(r0, r1);                    \
        __m128 __t2 = _mm_unpacklo_ps(r2, r3);                    \
        __m128 __t1 = _mm_unpackhi_ps(r0, r1);                    \
        __m128 __t3 = _mm_unpackhi_ps(r2, r3);                    \
        (r0) = _mm_movelh_ps(__t0, __t2);                         \
        (r1) = _mm_movehl_ps(__t2, __t0);                         \
        (r2) = _mm_movelh_ps(__t1, __t3);                         \
        (r3) = _mm_movehl_ps(__t3, __t1);                         \
    } while (0)

#endif
