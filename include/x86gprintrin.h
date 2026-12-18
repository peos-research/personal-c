/* x86gprintrin.h: pecc's intrinsics of the general registers (pecc,
   "TV. Vectors in C"): POPCNT, LZCNT, BMI, BMI2, ia32intrin.h's, XSAVE
   and FXSR. Each is a macro over one of pecc's builtins (peccgen.c's
   math_call), which is its instruction (also at -O0; the IR at -O2 takes
   the BMI ones as its own operations), its arguments evaluated once,
   constant ones folded. In a function whose target lacks the extension
   one needs it is an error (`__builtin_tzcnt_u32 needs
   __attribute__((target("bmi"))) or -mbmi`); those of ia32intrin.h need
   none (crc32: SSE4.2). The defined cases are the instruction's: tzcnt
   and lzcnt of 0 the width, bzhi with an index of the width or more the
   value, bextr with a start of the width or more 0, a length of the
   width or more every bit from the start. A function using rdtsc,
   rdtscp, rdpmc, pause, the flags, xgetbv, xsetbv, xsave, xrstor,
   fxsave or fxrstor stays out of the IR (one-pass code). Included by
   immintrin.h and x86intrin.h. */
#ifndef _PECC_X86GPRINTRIN_H
#define _PECC_X86GPRINTRIN_H

/* (the builtins' prototypes: peccdefs.h) */

/* ---- POPCNT ------------------------------------------------------------- */
#define _mm_popcnt_u32(x) __builtin_popcnt_u32((x))
#define _mm_popcnt_u64(x) __builtin_popcnt_u64((x))

/* ---- LZCNT -------------------------------------------------------------- */
#define __lzcnt16(x) ((unsigned short)(__builtin_lzcnt_u32((unsigned short)(x)) - 16))
#define __lzcnt32(x) __builtin_lzcnt_u32((x))
#define __lzcnt64(x) __builtin_lzcnt_u64((x))
#define _lzcnt_u32(x) __builtin_lzcnt_u32((x))
#define _lzcnt_u64(x) __builtin_lzcnt_u64((x))

/* ---- BMI ---------------------------------------------------------------- */
/* (16 bits: a bit above them, so that 0 gives 16) */
#define __tzcnt_u16(x) ((unsigned short)__builtin_tzcnt_u32((unsigned short)(x) | 0x10000u))
#define _tzcnt_u16(x) __tzcnt_u16(x)
#define __tzcnt_u32(x) __builtin_tzcnt_u32((x))
#define _tzcnt_u32(x) __builtin_tzcnt_u32((x))
#define __tzcnt_u64(x) __builtin_tzcnt_u64((x))
#define _tzcnt_u64(x) __builtin_tzcnt_u64((x))
#define _mm_tzcnt_32(x) ((int)__builtin_tzcnt_u32((x)))
#define _mm_tzcnt_64(x) ((long long)__builtin_tzcnt_u64((x)))
#define __andn_u32(x, y) __builtin_andn_u32((x), (y))
#define _andn_u32(x, y) __builtin_andn_u32((x), (y))
#define __andn_u64(x, y) __builtin_andn_u64((x), (y))
#define _andn_u64(x, y) __builtin_andn_u64((x), (y))
#define __bextr_u32(x, c) __builtin_bextr_u32((x), (c))
#define __bextr_u64(x, c) __builtin_bextr_u64((x), (c))
#define _bextr_u32(x, s, l) __builtin_bextr_u32((x), ((unsigned)(s) & 255u) | ((unsigned)(l) & 255u) << 8)
#define _bextr_u64(x, s, l) __builtin_bextr_u64((x), ((unsigned)(s) & 255u) | ((unsigned)(l) & 255u) << 8)
#define __blsi_u32(x) __builtin_blsi_u32((x))
#define _blsi_u32(x) __builtin_blsi_u32((x))
#define __blsi_u64(x) __builtin_blsi_u64((x))
#define _blsi_u64(x) __builtin_blsi_u64((x))
#define __blsmsk_u32(x) __builtin_blsmsk_u32((x))
#define _blsmsk_u32(x) __builtin_blsmsk_u32((x))
#define __blsmsk_u64(x) __builtin_blsmsk_u64((x))
#define _blsmsk_u64(x) __builtin_blsmsk_u64((x))
#define __blsr_u32(x) __builtin_blsr_u32((x))
#define _blsr_u32(x) __builtin_blsr_u32((x))
#define __blsr_u64(x) __builtin_blsr_u64((x))
#define _blsr_u64(x) __builtin_blsr_u64((x))

/* ---- BMI2 --------------------------------------------------------------- */
#define _bzhi_u32(x, i) __builtin_bzhi_u32((x), (i))
#define _bzhi_u64(x, i) __builtin_bzhi_u64((x), (unsigned)(i))
#define _pdep_u32(x, m) __builtin_pdep_u32((x), (m))
#define _pdep_u64(x, m) __builtin_pdep_u64((x), (m))
#define _pext_u32(x, m) __builtin_pext_u32((x), (m))
#define _pext_u64(x, m) __builtin_pext_u64((x), (m))
#define _mulx_u64(x, y, hi) __builtin_mulx_u64((x), (y), (hi))
/* (a 64-bit product, as gcc's; the folded bzhi of constants: BMI2's
   error where the target lacks it, and no code) */
#define _mulx_u32(x, y, hi) \
    ({ unsigned long long __pecc_p = (unsigned long long)(unsigned)(x) * (unsigned)(y); \
       (void)__builtin_bzhi_u32(0u, 0u); \
       *(hi) = (unsigned)(__pecc_p >> 32); (unsigned)__pecc_p; })

/* ---- ia32intrin.h ------------------------------------------------------- */
#define __bsfd(x) __builtin_ctz((x))
#define __bsrd(x) (31 - __builtin_clz((x)))
#define __bswapd(x) ((int)__builtin_bswap32((x)))
#define __bsfq(x) __builtin_ctzll((x))
#define __bsrq(x) (63 - __builtin_clzll((x)))
#define __bswapq(x) ((long long)__builtin_bswap64((x)))
#define __crc32b(c, v) __builtin_crc32c_u8((c), (v))
#define __crc32w(c, v) __builtin_crc32c_u16((c), (v))
#define __crc32d(c, v) __builtin_crc32c_u32((c), (v))
#define __crc32q(c, v) __builtin_crc32c_u64((c), (v))
#define __popcntd(x) __builtin_popcount((x))
#define __popcntq(x) __builtin_popcountll((x))
#define __rdpmc(s) __builtin_pecc_rdpmc((s))
#define __rdtsc() __builtin_pecc_rdtsc()
#define __rdtscp(p) __builtin_pecc_rdtscp((p))
/* (the count converted to the value's type: taken modulo its width) */
#define __rolb(x, c) __builtin_rotateleft8((x), (c))
#define __rolw(x, c) __builtin_rotateleft16((x), (c))
#define __rold(x, c) __builtin_rotateleft32((x), (c))
#define __rolq(x, c) __builtin_rotateleft64((x), (c))
#define __rorb(x, c) __builtin_rotateright8((x), (c))
#define __rorw(x, c) __builtin_rotateright16((x), (c))
#define __rord(x, c) __builtin_rotateright32((x), (c))
#define __rorq(x, c) __builtin_rotateright64((x), (c))
#define __pause() __builtin_pecc_pause()
#define __readeflags() __builtin_pecc_readeflags()
#define __writeeflags(x) __builtin_pecc_writeeflags((x))
#define _bit_scan_forward(a) __bsfd(a)
#define _bit_scan_reverse(a) __bsrd(a)
#define _bswap(a) __bswapd(a)
#define _bswap64(a) __bswapq(a)
#define _popcnt32(a) __popcntd(a)
#define _popcnt64(a) __popcntq(a)
#define _rdpmc(a) __rdpmc(a)
#define _rdtsc() __rdtsc()
#define _rdtscp(a) __rdtscp(a)
#define _rotwl(a, b) __rolw((a), (b))
#define _rotwr(a, b) __rorw((a), (b))
#define _rotl(a, b) __rold((a), (b))
#define _rotr(a, b) __rord((a), (b))
#define _lrotl(a, b) __rolq((a), (b))
#define _lrotr(a, b) __rorq((a), (b))

/* ---- XSAVE, FXSR -------------------------------------------------------- */
#define _xgetbv(c) __builtin_pecc_xgetbv((c))
#define _xsetbv(c, v) __builtin_pecc_xsetbv((c), (v))
#define _xsave(p, m) __builtin_pecc_xsave((p), (m))
#define _xrstor(p, m) __builtin_pecc_xrstor((p), (m))
#define _xsave64(p, m) __builtin_pecc_xsave64((p), (m))
#define _xrstor64(p, m) __builtin_pecc_xrstor64((p), (m))
#define _fxsave(p) __builtin_pecc_fxsave((p))
#define _fxrstor(p) __builtin_pecc_fxrstor((p))
#define _fxsave64(p) __builtin_pecc_fxsave64((p))
#define _fxrstor64(p) __builtin_pecc_fxrstor64((p))

#endif
