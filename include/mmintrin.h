/* mmintrin.h: MMX intrinsics, pecc's (pecc, "TV. Vectors in C").
   pecc has no MMX operations: this header gives only the 8-byte type
   __m64 (as xmmintrin.h, which it includes), for code that includes
   <mmintrin.h> before the SSE headers and uses none of MMX's own
   intrinsics (libvpx's VP8 quantizer). */
#ifndef _PECC_MMINTRIN_H
#define _PECC_MMINTRIN_H
#include <xmmintrin.h>
#endif
