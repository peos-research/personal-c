/* AVX2 with more vectors than there are registers, each read again from the
 * frame by instructions of every operand kind; gathers and masked moves;
 * scalars in vectors; calls made last after ymm code. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
typedef unsigned long long u64;
typedef unsigned u32;
#define N __attribute__((noinline))

static u64 hash(const void *p, size_t n) { u64 h = 7; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const unsigned char *)p)[i]; return h; }
static unsigned char in[2048];

#define L(k) _mm256_loadu_si256((const __m256i *)(p + 32 * (k)))
N static u64 press(const unsigned char *p, int c, u64 g)
{
    __m256i a = L(0), b = L(1), d = L(2), e = L(3), f = L(4), h = L(5), i = L(6), j = L(7), k = L(8), l = L(9), m = L(10), n = L(11), o = L(12), q = L(13), r = L(14), s = L(15), t = L(16), u = L(17), x = L(18), y = L(19);
    __m256i ones = _mm256_cmpeq_epi32(a, a), out[24];
    u64 sum = 0;
    for (int z = 0; z < c; z++) {
        a = _mm256_add_epi32(a, _mm256_blendv_epi8(b, d, e)), b = _mm256_blendv_epi8(f, a, h), d = _mm256_blendv_epi8(d, i, j);
        e = _mm256_sll_epi32(e, _mm256_castsi256_si128(k)), f = _mm256_srl_epi64(l, _mm256_castsi256_si128(m)), h = _mm256_sra_epi16(h, _mm256_castsi256_si128(n));
        i = _mm256_slli_epi32(o, 3), j = _mm256_srai_epi16(q, 5), k = _mm256_srli_si256(r, 3), l = _mm256_shuffle_epi32(s, 0x1b);
        m = _mm256_insert_epi32(t, (int)g + z, 5), n = _mm256_insert_epi64(u, g * z, 2), o = _mm256_insert_epi8(x, (char)g, 9), q = _mm256_insert_epi16(y, 77, 3);
        sum += _mm256_extract_epi32(r, 7) + _mm256_extract_epi64(s, 1) + _mm256_movemask_epi8(t) + _mm256_testz_si256(u, x) * 3 + _mm256_testc_si256(y, a) * 5;
        r = _mm256_xor_si256(r, _mm256_permute2x128_si256(a, b, 0x21)), s = _mm256_permutevar8x32_epi32(s, d), t = _mm256_andnot_si256(ones, t), u = _mm256_sub_epi8(u, ones);
        x = _mm256_castsi128_si256(_mm256_extracti128_si256(x, 1)), x = _mm256_inserti128_si256(x, _mm256_castsi256_si128(y), 1), y = _mm256_mullo_epi32(y, a);
        g = g * 5 + sum;
    }
    out[0] = a, out[1] = b, out[2] = d, out[3] = e, out[4] = f, out[5] = h, out[6] = i, out[7] = j, out[8] = k, out[9] = l, out[10] = m, out[11] = n, out[12] = o, out[13] = q, out[14] = r, out[15] = s, out[16] = t, out[17] = u, out[18] = x, out[19] = y, out[20] = ones;
    return hash(out, 21 * 32) ^ sum;
}
/* a mask and what it chooses from both in the frame, a constant too; constants and words of the frame put in */
N static u64 blends(const unsigned char *p, int c, u64 g, u64 g1, u64 g2)
{
    __m256i a = L(0), b = L(1), d = L(2), e = L(3), f = L(4), h = L(5), i = L(6), j = L(7), k = L(8), l = L(9), m = L(10), n = L(11), o = L(12), q = L(13), r = L(14), s = L(15), t = L(16), u = L(17), out[18];
    const __m256i seven = _mm256_set1_epi8(7), byte = _mm256_setr_epi32(1, 2, 3, 4, 5, 6, 7, 8);
    u64 g3 = g1 * 3, g4 = g1 * 5, g5 = g2 * 7, g6 = g2 * 9, g7 = g ^ g2, g8 = g + g1, g9 = g - g2, ga = g * 11, gb = g * 13;
    for (int z = 0; z < c; z++) {
        a = _mm256_add_epi8(_mm256_blendv_epi8(a, seven, u), b), b = _mm256_blendv_epi8(b, byte, t), d = _mm256_xor_si256(d, _mm256_blendv_epi8(s, seven, r));
        e = _mm256_blendv_epi8(q, o, n), f = _mm256_blendv_epi8(m, l, k), h = _mm256_blendv_epi8(j, i, h);
        i = _mm256_insert_epi64(i, g3, 1), j = _mm256_insert_epi64(j, g4, 0), k = _mm256_insert_epi32(k, (int)g5, 1), l = _mm256_insert_epi32(l, 1234, 3), m = _mm256_insert_epi64(m, 77, 1);
        n = _mm256_add_epi8(n, a), o = _mm256_sub_epi8(o, b), q = _mm256_xor_si256(q, d), r = _mm256_add_epi8(r, e), s = _mm256_sub_epi8(s, f), t = _mm256_xor_si256(t, h), u = _mm256_add_epi8(u, a);
        g3 += g4 ^ z, g4 = g4 * 3 + g5, g5 ^= g6 >> 3, g6 += g7 * 5, g7 ^= g8, g8 = g8 * 7 + g9, g9 ^= ga, ga += gb, gb = gb * 3 + g3;
    }
    out[0] = a, out[1] = b, out[2] = d, out[3] = e, out[4] = f, out[5] = h, out[6] = i, out[7] = j, out[8] = k, out[9] = l, out[10] = m, out[11] = n, out[12] = o, out[13] = q, out[14] = r, out[15] = s, out[16] = t, out[17] = u;
    return hash(out, sizeof out) ^ g3 ^ g4 ^ g5 ^ g6 ^ g7 ^ g8 ^ g9 ^ ga ^ gb;
}
#define F(k) _mm256_loadu_ps(p + 8 * (k))
N static u64 fpress(const float *p, int c, float g)
{
    __m256 a = F(0), b = F(1), d = F(2), e = F(3), h = F(4), i = F(5), j = F(6), k = F(7), l = F(8), m = F(9), n = F(10), o = F(11), q = F(12), r = F(13), s = F(14), t = F(15), u = F(16), x = F(17);
    __m256 out[18];
    for (int z = 0; z < c; z++) {
        a = _mm256_fmadd_ps(a, b, d), b = _mm256_fmsub_ps(e, h, b), d = _mm256_fnmadd_ps(i, j, d), e = _mm256_blendv_ps(e, k, l);
        h = _mm256_blendv_ps(m, h, n), i = _mm256_sub_ps(o, _mm256_mul_ps(q, i)), j = _mm256_max_ps(r, j), k = _mm256_min_ps(s, k), l = _mm256_unpacklo_ps(t, u), m = _mm256_permute_ps(x, 0x39);
        n = _mm256_add_ps(n, _mm256_set1_ps(g)), o = _mm256_and_ps(o, a), q = _mm256_shuffle_ps(q, b, 0x4e), r = _mm256_cmp_ps(d, e, _CMP_LT_OQ);
        r = _mm256_and_ps(r, h), s = _mm256_round_ps(s, 1), t = _mm256_hadd_ps(t, i), u = _mm256_mul_ps(u, j), x = _mm256_or_ps(x, _mm256_andnot_ps(k, l));
        a = _mm256_mul_ps(a, _mm256_set1_ps(0.25f)), t = _mm256_mul_ps(t, _mm256_set1_ps(0.25f)), u = _mm256_min_ps(u, _mm256_set1_ps(1000)), d = _mm256_mul_ps(d, _mm256_set1_ps(0.125f));
        b = _mm256_mul_ps(b, _mm256_set1_ps(0.25f)), x = _mm256_min_ps(x, _mm256_set1_ps(100)), i = _mm256_mul_ps(i, _mm256_set1_ps(0.0625f));
        g += 0.5f;
    }
    out[0] = a, out[1] = b, out[2] = d, out[3] = e, out[4] = h, out[5] = i, out[6] = j, out[7] = k, out[8] = l, out[9] = m, out[10] = n, out[11] = o, out[12] = q, out[13] = r, out[14] = s, out[15] = t, out[16] = u, out[17] = x;
    for (int z = 0; z < 18; z++)        /* (which NaN it is, is nobody's to say) */
        out[z] = _mm256_blendv_ps(out[z], _mm256_set1_ps(1), _mm256_cmp_ps(out[z], out[z], _CMP_UNORD_Q));
    return hash(out, sizeof out);
}
/* halves of vectors moved, the second in the frame */
#define X(k) _mm_loadu_ps(p + 4 * (k))
N static u64 halves(const float *p, int c)
{
    __m128 a = X(0), b = X(1), d = X(2), e = X(3), f = X(4), h = X(5), i = X(6), j = X(7), k = X(8), l = X(9), m = X(10), n = X(11), o = X(12), q = X(13), r = X(14), s = X(15), t = X(16), u = X(17), out[18];
    for (int z = 0; z < c; z++) {
        a = _mm_movehl_ps(a, u), b = _mm_movelh_ps(b, t), d = _mm_movehl_ps(s, d), e = _mm_movelh_ps(r, e), f = _mm_movehl_ps(f, q), h = _mm_movelh_ps(h, o), i = _mm_movehl_ps(n, i), j = _mm_movelh_ps(m, j);
        k = _mm_unpacklo_ps(k, a), l = _mm_unpackhi_ps(l, b), m = _mm_unpacklo_ps(m, d), n = _mm_unpackhi_ps(n, e), o = _mm_unpacklo_ps(o, f), q = _mm_unpackhi_ps(q, h), r = _mm_unpacklo_ps(r, i), s = _mm_unpackhi_ps(s, j);
        t = _mm_movehl_ps(t, k), u = _mm_movelh_ps(u, l);
    }
    out[0] = a, out[1] = b, out[2] = d, out[3] = e, out[4] = f, out[5] = h, out[6] = i, out[7] = j, out[8] = k, out[9] = l, out[10] = m, out[11] = n, out[12] = o, out[13] = q, out[14] = r, out[15] = s, out[16] = t, out[17] = u;
    return hash(out, sizeof out);
}
/* gathers, masked moves, broadcasts of what is in the frame */
N static u64 gathers(const int *t, int c, u32 n)
{
    __m256i ix = _mm256_set_epi32(1, 3, 5, 7, 0, 2, 4, 6), a = _mm256_setzero_si256();
    for (int z = 0; z < c; z++) {
        __m256i m = _mm256_cmpgt_epi32(_mm256_add_epi32(ix, a), _mm256_set1_epi32((int)n));
        ix = _mm256_mask_i32gather_epi32(ix, t, _mm256_and_si256(ix, _mm256_set1_epi32(63)), m, 4);
        a = _mm256_add_epi32(a, _mm256_i32gather_epi32(t + z, _mm256_and_si256(ix, _mm256_set1_epi32(31)), 4));
        int o[8] = { 0 };
        _mm256_maskstore_epi32(o, m, a);
        a = _mm256_xor_si256(a, _mm256_maskload_epi32(o, _mm256_slli_epi32(a, 7)));
    }
    int o[8]; _mm256_storeu_si256((__m256i *)o, _mm256_xor_si256(a, ix));
    return hash(o, 32);
}

/* scalars of vectors, and a call of another function last, after ymm code */
N static float mins(float a, float b) { return _mm_cvtss_f32(_mm_min_ss(_mm_set_ss(a), _mm_max_ss(_mm_set_ss(b), _mm_set_ss(1.5f)))); }
N static double minsd(double a, double b) { return _mm_cvtsd_f64(_mm_min_sd(_mm_set_sd(a), _mm_max_sd(_mm_set_sd(b), _mm_set_sd(1.5)))); }
N static float moves(float a, float b) { __m128 x = _mm_set_ps(1, 2, 3, a); x = _mm_move_ss(x, _mm_set_ss(b)); return _mm_cvtss_f32(x) + _mm_cvtss_f32(_mm_shuffle_ps(x, x, 1)); }
N static double movesd(double a, double b) { __m128d x = _mm_set_pd(1, a); x = _mm_move_sd(x, _mm_set_sd(b)); return _mm_cvtsd_f64(x) + _mm_cvtsd_f64(_mm_unpackhi_pd(x, x)); }
N static int last(int *p, int n) { return (int)((u32)p[0] * 3 + n); }
N static int tail(int *p, int n)
{
    __m256i a = _mm256_loadu_si256((const __m256i *)p);
    _mm256_storeu_si256((__m256i *)p, _mm256_add_epi32(a, _mm256_set1_epi32(n)));
    __attribute__((musttail)) return last(p, n);
}
N static int through(int *p, int n, int (*f)(int *, int))
{
    __m256i a = _mm256_loadu_si256((const __m256i *)p);
    _mm256_storeu_si256((__m256i *)p, _mm256_mullo_epi32(a, _mm256_set1_epi32(n)));
    return f(p, n) ^ 1;
}

int main(void)
{
    static float fl[18 * 8]; static int t[128];
    u32 r = 99;
    for (int i = 0; i < 2048; i++) r = r * 1103515245 + 12345, in[i] = r >> 16;
    for (int i = 0; i < 18 * 8; i++) r = r * 1103515245 + 12345, fl[i] = (int)(r >> 20) / 64.0f - 30;
    for (int i = 0; i < 128; i++) r = r * 1103515245 + 12345, t[i] = r >> 20;
    for (int c = 0; c < 5; c++) {
        printf("%016llx\n", press(in, c, 0x1234567890abll));
        printf("%016llx\n", blends(in, c, 0x1234567890abll, 0x7777777ll, 0x123123123123ll));
        printf("%016llx\n", fpress(fl, c, 0.5f));
        printf("%016llx\n", halves(fl, c));
        printf("%016llx\n", gathers(t, c, 3));
        printf("%g %g %g %g\n", mins(c, 2), minsd(2, c), moves(c, 2), movesd(c, 3));
        printf("%d\n", tail(t, c));
        printf("%d\n", through(t, c, last));
    }
    return 0;
}
