/* pmmintrin.h: SSE3 intrinsics, pecc's (pecc, "TV.
   Vectors in C"). Usable in a function with target("sse3") (or a wider
   target, or -msse3); pecc refuses them elsewhere. */
#ifndef _PECC_PMMINTRIN_H
#define _PECC_PMMINTRIN_H

#include <emmintrin.h>

/* MXCSR's denormals-are-zero bit */
#define _MM_DENORMALS_ZERO_MASK 0x0040
#define _MM_DENORMALS_ZERO_ON 0x0040
#define _MM_DENORMALS_ZERO_OFF 0x0000
#define _MM_SET_DENORMALS_ZERO_MODE(m) _mm_setcsr((_mm_getcsr() & ~_MM_DENORMALS_ZERO_MASK) | (m))
#define _MM_GET_DENORMALS_ZERO_MODE() (_mm_getcsr() & _MM_DENORMALS_ZERO_MASK)

#define _mm_addsub_ps(a, b) ((__m128)__builtin_ia32_addsubps(a, b))
#define _mm_addsub_pd(a, b) ((__m128d)__builtin_ia32_addsubpd(a, b))
#define _mm_hadd_ps(a, b) ((__m128)__builtin_ia32_haddps(a, b))
#define _mm_hadd_pd(a, b) ((__m128d)__builtin_ia32_haddpd(a, b))
#define _mm_hsub_ps(a, b) ((__m128)__builtin_ia32_hsubps(a, b))
#define _mm_hsub_pd(a, b) ((__m128d)__builtin_ia32_hsubpd(a, b))
#define _mm_movehdup_ps(a) ((__m128)__builtin_ia32_movshdup(a))
#define _mm_moveldup_ps(a) ((__m128)__builtin_ia32_movsldup(a))
#define _mm_movedup_pd(a) _mm_shuffle_pd(a, a, 0)
#define _mm_loaddup_pd(p) _mm_load1_pd(p)

#endif
