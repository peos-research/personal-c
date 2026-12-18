/* nmmintrin.h: SSE4.2 intrinsics, pecc's (pecc,
   "TV. Vectors in C"): the 64-bit compare and crc32; the string compares
   are in smmintrin.h, as in gcc's. */
#ifndef _PECC_NMMINTRIN_H
#define _PECC_NMMINTRIN_H

#include <smmintrin.h>

#define _mm_cmpgt_epi64(a, b) ((__m128i)(__PECC_DI(a) > __PECC_DI(b)))

/* crc32: a CRC-32C (Castagnoli) taken on by a value's bytes, the lowest
   first; pecc's builtins (math_call), the instruction: an error where the
   function's target has no SSE4.2 */
unsigned int __builtin_crc32c_u8(unsigned int, unsigned char);
unsigned int __builtin_crc32c_u16(unsigned int, unsigned short);
unsigned int __builtin_crc32c_u32(unsigned int, unsigned int);
unsigned long long __builtin_crc32c_u64(unsigned long long, unsigned long long);
#define _mm_crc32_u8(crc, v) __builtin_crc32c_u8((crc), (v))
#define _mm_crc32_u16(crc, v) __builtin_crc32c_u16((crc), (v))
#define _mm_crc32_u32(crc, v) __builtin_crc32c_u32((crc), (v))
#define _mm_crc32_u64(crc, v) __builtin_crc32c_u64((crc), (v))

#endif
