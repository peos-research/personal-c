/* AVX-512 with more vectors than there are registers, each read again from the
 * frame by instructions of every operand kind; masked gathers and stores; and
 * operations with their own rounding. At x86-64-v4 only. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
typedef unsigned long long u64;
typedef unsigned u32;
#define N __attribute__((noinline))

static u64 hash(const void *p, size_t n) { u64 h = 7; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const unsigned char *)p)[i]; return h; }
static unsigned char in[4096];

#define Z(k) _mm512_loadu_si512(p + 64 * (k))
N static u64 zpress(const unsigned char *p, int c, long long g)
{
    __m512i a = Z(0), b = Z(1), d = Z(2), e = Z(3), f = Z(4), h = Z(5), i = Z(6), j = Z(7), k = Z(8), l = Z(9), m = Z(10), n = Z(11), o = Z(12), q = Z(13), r = Z(14), s = Z(15), t = Z(16), u = Z(17), x = Z(18), y = Z(19);
    __m512i A = Z(20), B = Z(21), C = Z(22), D = Z(23), E = Z(24), G = Z(25), H = Z(26), I = Z(27), J = Z(28), K = Z(29), LL = Z(30), MM = Z(31), ones = _mm512_set1_epi32(-1), out[36];
    __mmask16 w = 0x5a5a; __mmask64 v = 0x123456789abcdefull;
    for (int z = 0; z < c; z++) {
        a = _mm512_mask_add_epi32(a, w, b, d), b = _mm512_ternarylogic_epi32(b, e, f, 0x96), d = _mm512_maskz_sub_epi64((__mmask8)w, h, d);
        e = _mm512_mask_blend_epi8(v, i, j), f = _mm512_permutex2var_epi32(f, k, l), h = _mm512_slli_epi32(m, 3), i = _mm512_srai_epi64(n, 7), j = _mm512_shuffle_epi32(o, 0x1b);
        k = _mm512_inserti64x4(q, _mm512_extracti64x4_epi64(r, 1), 0), l = _mm512_inserti32x4(s, _mm512_extracti32x4_epi32(t, 3), 2), m = _mm512_xor_si512(m, ones), n = _mm512_cvtepi32_epi64(_mm512_castsi512_si256(u));
        o = _mm512_zextsi256_si512(_mm512_cvtepi32_epi16(x)), q = _mm512_maskz_compress_epi32(w, y), r = _mm512_mask_expand_epi32(r, w, A), s = _mm512_mullo_epi32(B, s);
        t = _mm512_set1_epi64(g), u = _mm512_mask_set1_epi32(u, w, (int)g), x = _mm512_maskz_shuffle_epi8(v, C, x), y = _mm512_alignr_epi32(D, y, 5);
        w ^= _mm512_cmpgt_epi32_mask(E, a) ^ _mm512_test_epi32_mask(G, b), v ^= _mm512_cmpeq_epi8_mask(H, d) ^ _mm512_movepi8_mask(I);
        A = _mm512_add_epi32(A, J), B = _mm512_sub_epi8(B, K), C = _mm512_avg_epu8(C, LL), D = _mm512_rol_epi32(MM, 9), E = _mm512_unpacklo_epi8(E, a), G = _mm512_add_epi32(G, ones);
        H = _mm512_movm_epi8(v), I = _mm512_mask_mov_epi32(I, w, H), J = _mm512_srli_epi16(J, 1), K = _mm512_max_epu8(K, b), LL = _mm512_xor_si512(LL, e), MM = _mm512_sub_epi64(MM, h);
        g = (long long)((u64)g * 7 + w + v);
    }
    out[0] = a, out[1] = b, out[2] = d, out[3] = e, out[4] = f, out[5] = h, out[6] = i, out[7] = j, out[8] = k, out[9] = l, out[10] = m, out[11] = n, out[12] = o, out[13] = q, out[14] = r, out[15] = s, out[16] = t, out[17] = u, out[18] = x, out[19] = y;
    out[20] = A, out[21] = B, out[22] = C, out[23] = D, out[24] = E, out[25] = G, out[26] = H, out[27] = I, out[28] = J, out[29] = K, out[30] = LL, out[31] = MM;
    return hash(out, 32 * 64) ^ g;
}
/* the same for the 32 ymm registers, all ones made in one of the upper 16 */
#define Y(k) _mm256_loadu_si256((const __m256i *)(p + 32 * (k)))
N static u64 ypress(const unsigned char *p, int c)
{
    __m256i v[34], a = Y(0), b = Y(1), d = Y(2), e = Y(3), f = Y(4), h = Y(5), i = Y(6), j = Y(7), k = Y(8), l = Y(9), m = Y(10), n = Y(11), o = Y(12), q = Y(13), r = Y(14), s = Y(15), t = Y(16);
    __m256i A = Y(17), B = Y(18), C = Y(19), D = Y(20), E = Y(21), F = Y(22), G = Y(23), H = Y(24), I = Y(25), J = Y(26), K = Y(27), M = Y(28);
    for (int z = 0; z < c; z++) {
        __m256i ones = _mm256_cmpeq_epi32(a, a);
        a = _mm256_add_epi32(b, d), b = _mm256_sub_epi32(e, f), d = _mm256_xor_si256(h, i), e = _mm256_or_si256(j, k), f = _mm256_add_epi8(l, m), h = _mm256_sub_epi8(n, o);
        i = _mm256_add_epi16(q, r), j = _mm256_max_epi32(s, t), k = _mm256_min_epi32(A, B), l = _mm256_mullo_epi16(C, D), m = _mm256_avg_epu8(E, F), n = _mm256_unpackhi_epi16(G, H);
        o = _mm256_packs_epi16(I, J), q = _mm256_add_epi64(K, M), r = _mm256_sub_epi64(r, a), s = _mm256_xor_si256(s, b), t = _mm256_add_epi32(t, d), A = _mm256_sub_epi32(A, e);
        B = _mm256_xor_si256(B, f), C = _mm256_add_epi8(C, h), D = _mm256_sub_epi16(D, i), E = _mm256_add_epi32(E, j), F = _mm256_xor_si256(F, k), G = _mm256_add_epi32(G, l);
        H = _mm256_sub_epi32(H, m), I = _mm256_xor_si256(I, n), J = _mm256_add_epi16(J, o), K = _mm256_xor_si256(K, q), M = _mm256_add_epi8(M, ones), a = _mm256_sub_epi32(a, ones), J = _mm256_andnot_si256(J, ones);
    }
    v[0] = a, v[1] = b, v[2] = d, v[3] = e, v[4] = f, v[5] = h, v[6] = i, v[7] = j, v[8] = k, v[9] = l, v[10] = m, v[11] = n, v[12] = o, v[13] = q, v[14] = r, v[15] = s, v[16] = t;
    v[17] = A, v[18] = B, v[19] = C, v[20] = D, v[21] = E, v[22] = F, v[23] = G, v[24] = H, v[25] = I, v[26] = J, v[27] = K, v[28] = M;
    return hash(v, 29 * 32);
}
N static u64 zgather(const int *t, int c)
{
    __m512i ix = _mm512_set_epi32(1, 3, 5, 7, 9, 11, 13, 15, 0, 2, 4, 6, 8, 10, 12, 14);
    int o[32] = { 0 };
    for (int z = 0; z < c; z++) {
        ix = _mm512_and_si512(ix, _mm512_set1_epi32(63));
        ix = _mm512_mask_i32gather_epi32(ix, _mm512_cmpgt_epi32_mask(ix, _mm512_set1_epi32(z)), ix, t, 4);
        _mm512_mask_storeu_epi32(o + z, 0x7fff, ix);
        _mm512_mask_compressstoreu_epi32(o + 16, 0x1234, ix);
        ix = _mm512_add_epi32(ix, _mm512_maskz_loadu_epi32(0x0ff0, o));
    }
    _mm512_storeu_si512(o, ix);
    return hash(o, sizeof o);
}
N static __m128 rounded(__m128 a, __m128 b) { return _mm_add_round_ss(a, _mm_mul_round_ss(a, b, _MM_FROUND_TO_ZERO | _MM_FROUND_NO_EXC), _MM_FROUND_TO_POS_INF | _MM_FROUND_NO_EXC); }

int main(void)
{
    static int t[128];
    u32 r = 99;
    for (int i = 0; i < 4096; i++) r = r * 1103515245 + 12345, in[i] = r >> 16;
    for (int i = 0; i < 128; i++) r = r * 1103515245 + 12345, t[i] = r >> 20;
    for (int c = 0; c < 6; c++) {
        printf("%016llx\n", zpress(in, c, 0x1234567890abll));
        printf("%016llx\n", ypress(in + 7, c));
        printf("%016llx\n", zgather(t, c));
        printf("%.9g\n", _mm_cvtss_f32(rounded(_mm_set_ss(1.1f), _mm_set_ss(3.3f + c))));
    }
    return 0;
}
