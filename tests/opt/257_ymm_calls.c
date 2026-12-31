/* AVX2 vectors that a call has put into the frame (no vector register is kept over one): masks, both operands and
 * constants read from there by blends, words put in and taken out. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
typedef unsigned long long u64;
typedef uint8_t u8;
#define N __attribute__((noinline))
static u64 seed = 77;
N static u64 get(void) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return seed >> 7; }
static u64 hash(const void *p, size_t n) { u64 h = 7; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
#define L(k) _mm256_loadu_si256((const __m256i *)(p + 32 * (k)))
#define C(k) _mm256_setr_epi32(k, k * 3, k * 5, k * 7, k * 11, k * 13, k * 17, k * 19)

/* the mask in the frame, what it chooses a constant */
N static u64 of_consts(const u8 *p)
{
    __m256i a = L(0), b = L(1), d = L(2), e = L(3), f = L(4), h = L(5), i = L(6), j = L(7), k = L(8), l = L(9);
    __m256i m = _mm256_cmpgt_epi8(a, b), n = _mm256_cmpgt_epi8(d, e), o = _mm256_cmpgt_epi8(f, h), q = _mm256_cmpgt_epi8(i, j), r = _mm256_cmpgt_epi8(k, l);
    u64 s = get();
    __m256i v[10];
    v[0] = _mm256_blendv_epi8(a, C(101), m), v[1] = _mm256_blendv_epi8(b, C(102), n), v[2] = _mm256_blendv_epi8(d, C(103), o), v[3] = _mm256_blendv_epi8(e, C(104), q), v[4] = _mm256_blendv_epi8(f, C(105), r);
    v[5] = _mm256_blendv_epi8(C(106), h, n), v[6] = _mm256_blendv_epi8(C(107), i, o), v[7] = _mm256_blendv_epi8(C(108), C(109), q), v[8] = _mm256_blendv_epi8(j, C(110), r), v[9] = _mm256_blendv_epi8(k, l, m);
    return hash(v, sizeof v) ^ s;
}
/* sixteen values made after the call, chosen by masks from before it: one of them is in the last register */
N static u64 of_all(const u8 *p)
{
    __m256i m = _mm256_cmpgt_epi8(L(0), L(1)), n = _mm256_cmpgt_epi8(L(2), L(3)), o = _mm256_cmpgt_epi8(L(4), L(5)), q = _mm256_cmpgt_epi8(L(6), L(7)), r = _mm256_cmpgt_epi8(L(8), L(9));
    u64 s = get();
    __m256i a = _mm256_add_epi8(L(1), L(2)), b = _mm256_add_epi8(L(2), L(3)), c = _mm256_add_epi8(L(3), L(4)), d = _mm256_add_epi8(L(4), L(5)), e = _mm256_add_epi8(L(5), L(6)), f = _mm256_add_epi8(L(6), L(7)),
            g = _mm256_add_epi8(L(7), L(8)), h = _mm256_add_epi8(L(8), L(9)), i = _mm256_sub_epi8(L(1), L(2)), j = _mm256_sub_epi8(L(2), L(3)), k = _mm256_sub_epi8(L(3), L(4)), l = _mm256_sub_epi8(L(4), L(5)),
            t = _mm256_sub_epi8(L(5), L(6)), u = _mm256_sub_epi8(L(6), L(7));
    __m256i v[14];
    v[0] = _mm256_blendv_epi8(a, b, m), v[1] = _mm256_blendv_epi8(b, c, n), v[2] = _mm256_blendv_epi8(c, d, o), v[3] = _mm256_blendv_epi8(d, e, q), v[4] = _mm256_blendv_epi8(e, f, r), v[5] = _mm256_blendv_epi8(f, g, m);
    v[6] = _mm256_blendv_epi8(g, h, n), v[7] = _mm256_blendv_epi8(h, i, o), v[8] = _mm256_blendv_epi8(i, j, q), v[9] = _mm256_blendv_epi8(j, k, r), v[10] = _mm256_blendv_epi8(k, l, m), v[11] = _mm256_blendv_epi8(l, t, n);
    v[12] = _mm256_blendv_epi8(t, u, o), v[13] = _mm256_blendv_epi8(u, a, q);
    return hash(v, sizeof v) ^ s;
}
N static u64 of_all_ps(const float *p)
{
#define P(k) _mm256_loadu_ps(p + 8 * (k))
    __m256 m = _mm256_cmp_ps(P(0), P(1), _CMP_LT_OQ), n = _mm256_cmp_ps(P(2), P(3), _CMP_LT_OQ), o = _mm256_cmp_ps(P(4), P(5), _CMP_LT_OQ), q = _mm256_cmp_ps(P(6), P(7), _CMP_LT_OQ);
    u64 s = get();
    __m256 a = _mm256_add_ps(P(1), P(2)), b = _mm256_add_ps(P(2), P(3)), c = _mm256_add_ps(P(3), P(4)), d = _mm256_add_ps(P(4), P(5)), e = _mm256_add_ps(P(5), P(6)), f = _mm256_add_ps(P(6), P(7)),
           g = _mm256_add_ps(P(7), P(8)), h = _mm256_add_ps(P(8), P(9)), i = _mm256_sub_ps(P(1), P(2)), j = _mm256_sub_ps(P(2), P(3)), k = _mm256_sub_ps(P(3), P(4)), l = _mm256_sub_ps(P(4), P(5)),
           t = _mm256_sub_ps(P(5), P(6)), u = _mm256_sub_ps(P(6), P(7)), w = _mm256_mul_ps(P(1), P(3)), x = _mm256_mul_ps(P(2), P(4));
    __m256 v[16];
    v[0] = _mm256_blendv_ps(a, b, m), v[1] = _mm256_blendv_ps(b, c, n), v[2] = _mm256_blendv_ps(c, d, o), v[3] = _mm256_blendv_ps(d, e, q), v[4] = _mm256_blendv_ps(e, f, m), v[5] = _mm256_blendv_ps(f, g, n), v[6] = _mm256_blendv_ps(g, h, o), v[7] = _mm256_blendv_ps(h, i, q);
    v[8] = _mm256_blendv_ps(i, j, m), v[9] = _mm256_blendv_ps(j, k, n), v[10] = _mm256_blendv_ps(k, l, o), v[11] = _mm256_blendv_ps(l, t, q), v[12] = _mm256_blendv_ps(t, u, m), v[13] = _mm256_blendv_ps(u, w, n), v[14] = _mm256_blendv_ps(w, x, o), v[15] = _mm256_blendv_ps(x, a, q);
    return hash(v, sizeof v) ^ s;
}
/* words from the frame and constants put into vectors from the frame */
N static u64 put_in(const u8 *p)
{
    u64 a = get(), b = get(), c = get(), d = get(), e = get(), f = get(), g = get(), h = get();
    __m128i x = _mm_loadu_si128((const __m128i *)p), y = _mm_loadu_si128((const __m128i *)(p + 16)), z = _mm_loadu_si128((const __m128i *)(p + 32));
    __m256i w = L(3);
    u64 s = get();
    __m128i v[8];
    v[0] = _mm_insert_epi64(x, (long long)a, 1), v[1] = _mm_insert_epi64(y, (long long)b, 0), v[2] = _mm_insert_epi32(z, (int)c, 2), v[3] = _mm_insert_epi16(x, (int)(d & 0xffff), 5), v[4] = _mm_insert_epi8(y, (int)(e & 255), 9);
    v[5] = _mm_insert_epi32(z, 1234567, 1), v[6] = _mm_insert_epi64(x, 0x123456789abcdefll, 0), v[7] = _mm_insert_epi16(y, 77, 2);
    w = _mm256_insert_epi64(w, (long long)f, 2), w = _mm256_insert_epi32(w, (int)g, 1), w = _mm256_insert_epi16(w, (short)h, 12);
    s ^= hash(&w, sizeof w) ^ (u64)_mm_extract_epi64(z, 1) ^ (u64)_mm_extract_epi32(y, 2) ^ (u64)_mm_extract_epi16(x, 3) ^ a ^ b ^ c ^ d ^ e ^ f ^ g ^ h;
    return hash(v, sizeof v) ^ s;
}

int main(void)
{
    static u8 in[1024]; static float fl[128];
    for (int i = 0; i < 1024; i++) in[i] = (u8)get();
    for (int i = 0; i < 128; i++) fl[i] = (float)((int)(get() & 4095) - 2000) / 8;
    for (int i = 0; i < 4; i++)
        printf("%llx %llx %llx %llx\n", of_consts(in + i), of_all(in + i * 3), of_all_ps(fl + i), put_in(in + i));
    return 0;
}
