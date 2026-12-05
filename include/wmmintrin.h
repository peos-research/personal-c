/* wmmintrin.h: PCLMUL intrinsics, pecc's (pecc, "TV. Vectors in
   C"): the carry-less multiplication only (no AES). PCLMUL is in no
   x86-64 level: usable in a function with target("pclmul") or under
   -mpclmul, after checking the CPU (__builtin_cpu_supports("pclmul"),
   ). */
#ifndef _PECC_WMMINTRIN_H
#define _PECC_WMMINTRIN_H

#include <emmintrin.h>

/* the product of a's and b's 64-bit halves imm selects (bit 0 a's, bit 4
   b's: 0 low, 1 high), 128 bits */
#define _mm_clmulepi64_si128(a, b, imm) \
    ((__m128i)__builtin_ia32_pclmulqdq128((__v2di)(a), (__v2di)(b), (imm)))

#endif
