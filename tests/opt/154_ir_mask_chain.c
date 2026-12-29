/* The headers' mask intrinsics are C arithmetic on integers: the chains
   (k to integer to k, a test of either, kunpck) stay in mask registers at
   x86-64-v4, and a complement of a narrower value is never 0. Unsigned
   conversions: vcvtusi2sd's upper part is zeros in C, the operand's in
   _mm_cvtu64_sd. The hash is gcc's; where the CPU has no AVX-512 nothing
   is run */
#define HASH 0xe3c73ed0u
#include <stdio.h>
#include <string.h>
#include <immintrin.h>
#define N __attribute__((noinline, target("arch=x86-64-v4")))
typedef unsigned long long U;
typedef unsigned W16 __attribute__((vector_size(64)));
static unsigned H = 1;
static void mix(U x) { H = (H * 16777619 ^ (unsigned)x) * 16777619 ^ (unsigned)(x >> 32); }
N int g(int x) { return x * 7 + 1; }
N __mmask16 i1(__m512i a, __m512i b, __m512i c) { return _kand_mask16(_mm512_cmpgt_epi32_mask(a, b), _mm512_cmpgt_epi32_mask(b, c)); }
N __m512i i2(__m512i a, __m512i b, __m512i c) { __mmask16 m = _kandn_mask16(_mm512_cmpgt_epi32_mask(a, b), _mm512_cmplt_epi32_mask(b, c)); return _mm512_mask_add_epi32(a, m, b, c); }
N int i3(__m512i a, __m512i b) { if (_kortestz_mask16_u8(_mm512_cmpeq_epi32_mask(a, b), _mm512_cmpgt_epi32_mask(a, b))) return g(1); return 2; }
N int i4(__m512i a, __m512i b) { return _kortestc_mask16_u8(_mm512_cmpeq_epi32_mask(a, b), _mm512_cmpge_epi32_mask(a, b)); }
N int i5(__m512i a, __m512i b) { if (_kortestz_mask64_u8(_mm512_cmpeq_epi8_mask(a, b), _mm512_cmpgt_epi8_mask(a, b))) return g(1); return 2; }
N int i6(__m512i a, __m512i b) { return _kortestc_mask8_u8(_mm512_cmpeq_epi64_mask(a, b), _mm512_cmpge_epi64_mask(a, b)); }
N int i7(__m512i a, __m512i b) { return _ktestz_mask16_u8(_mm512_cmpeq_epi32_mask(a, b), _mm512_cmpgt_epi32_mask(a, b)); }
N __mmask32 i8(__m512i a, __m512i b) { return _mm512_kunpackw(_mm512_cmpeq_epi32_mask(a, b), _mm512_cmpgt_epi32_mask(a, b)); }
N __mmask64 i9(__m512i a, __m512i b) { return _mm512_kunpackd(_mm512_cmpeq_epi16_mask(a, b), _mm512_cmpgt_epi16_mask(a, b)); }
N __mmask16 ia(__m512i a, __m512i b) { return _mm512_kunpackb(_mm512_cmpeq_epi64_mask(a, b), _mm512_cmpgt_epi64_mask(a, b)); }
N __m512i ib(__m512i a, __m512i b, __mmask16 m) { return _mm512_mask_mov_epi32(a, _knot_mask16(m), b); }
N int ic(__m512i a, __m512i b) { U x = (unsigned)_mm512_cmpeq_epi8_mask(a, b); return ~x == 0; }
N int id(__m512i a, __m512i b) { unsigned short m = _mm512_cmpeq_epi32_mask(a, b); return (unsigned short)~m == 0; }
N int ie(__m512i a, __m512i b) { unsigned char m = _mm512_cmpeq_epi32_mask(a, b) | _mm512_cmpgt_epi32_mask(a, b); return m == 0; }
N double sum(const U *p, int n) { double s = 0; for (int i = 0; i < n; i++) s += (double)p[i] * 1.5; return s; }
N float sumf(const U *p, int n) { float s = 0; for (int i = 0; i < n; i++) s = s * .5f + (float)p[i]; return s; }
N double call2(double x) { return x * 3; }
N double viac(U a, double x) { double y = call2(x); return y + (double)a; }
N __m128d keep(__m128d a, __m128d b, U x) { return _mm_cvtu64_sd(_mm_add_sd(a, b), x); }
N __m128d keep2(__m128d a, U x) { return _mm_cvtu64_sd(a, x); }
N __m128 keep3(__m128 a, __m128 b, U x) { return _mm_cvtu64_ss(_mm_mul_ss(a, b), x); }
N U back(double d, float g) { return (U)d + (U)g; }
#define V(e, t) { t r_ = e; U q_[8] = { 0 }; memcpy(q_, &r_, sizeof r_); for (j = 0; j < 8; j++) mix(q_[j]); }
N void run(void)
{
    U p[7] = { 1, ~0ull, 1ull << 63, 0x8000000000000401, 12345678901234567, 0xfffffffffffffbff, 3 };
    W16 w[5];
    int i, k, j;
    for (i = 0; i < 16; i++) {
        w[0][i] = i * 2654435761u, w[1][i] = i % 3 ? w[0][i] : i * 77u;
        w[2][i] = w[0][i] - 1, w[3][i] = w[0][i] + (i >= 8), w[4][i] = i < 8 ? w[0][i] : 5;
    }
    for (i = 0; i < 5; i++)
        for (k = 0; k < 5; k++) {
            __m512i a = (__m512i)w[i], b = (__m512i)w[k], c = (__m512i)w[(i + k) % 5];
            mix(i1(a, b, c)), mix(i3(a, b)), mix(i4(a, b)), mix(i5(a, b)), mix(i6(a, b)), mix(i7(a, b));
            mix(i8(a, b)), mix(i9(a, b)), mix(ia(a, b)), mix(ic(a, b)), mix(id(a, b)), mix(ie(a, b));
            V(i2(a, b, c), __m512i) V(ib(a, b, 0x5a3c + i), __m512i)
        }
    V(sum(p, 7), double) V(sumf(p, 7), float) V(viac(p[3], 2.5), double)
    V(keep(_mm_set_pd(7, 8), _mm_set_pd(1, 2), p[2]), __m128d) V(keep2(_mm_set_pd(7, 8), p[5]), __m128d)
    V(keep3(_mm_set_ps(1, 2, 3, 4), _mm_set_ps(5, 6, 7, 8), p[1]), __m128)
    mix(back(1.7e19, 1.5e19f));
}
int main(void)
{
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512dq")) {
        run();
        if (H != HASH)
            printf("%#x\n", H);
    }
    puts("ok");
    return 0;
}
