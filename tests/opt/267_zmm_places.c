/* AVX-512 (x86-64-v4 only): an element known from the store before and repeated; all ones in one of the upper 16
 * registers while blends hold the lower ones; a blend with an operand never set, on a way never gone. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
typedef uint8_t u8; typedef uint64_t u64;
#define N __attribute__((noinline))
N static __m512 known_f(__m512 x, float s, float *f) { f[1] = s + 1; return _mm512_mul_ps(x, _mm512_set1_ps(f[1])); }
N static __m512d known_d(__m512d x, double s, double *f) { f[1] = s * 2; return _mm512_sub_pd(x, _mm512_set1_pd(f[1])); }
N static __m512i known_i(__m512i x, int s, int *f) { f[1] = s * 2; return _mm512_add_epi32(x, _mm512_set1_epi32(f[1])); }
N static __m256 known_y(__m256 x, float s, float *f) { f[1] = s + 1; return _mm256_mul_ps(x, _mm256_set1_ps(f[1])); }
N static void known_loop(__m512 *x, float s, float *f, int n) { for (int i = 0; i < n; i++) { f[i & 3] = s + i; x[i] = _mm512_mul_ps(x[i], _mm512_set1_ps(f[i & 3])); } }

#define L(p, k) _mm256_loadu_si256((const __m256i *)(p) + (k))
N static void ones(__m256i *p, int n)
{
    __m256i a = L(p, 0), b = L(p, 1), c = L(p, 2), d = L(p, 3), e = L(p, 4), f = L(p, 5), g = L(p, 6), h = L(p, 7);
    __m256i i = L(p, 8), j = L(p, 9), k = L(p, 10), l = L(p, 11), m = L(p, 12), o = L(p, 13), q = L(p, 14), r = L(p, 15);
    for (int z = 0; z < n; z++) {
        __m256i t = (__m256i)-(__v8sf)a;
        a = _mm256_blendv_epi8(a, b, c), b = _mm256_blendv_epi8(b, c, d), c = _mm256_blendv_epi8(c, d, e), d = _mm256_blendv_epi8(d, e, f);
        e = _mm256_blendv_epi8(e, f, g), f = _mm256_blendv_epi8(f, g, h), g = _mm256_blendv_epi8(g, h, i), h = _mm256_blendv_epi8(h, i, j);
        i = _mm256_blendv_epi8(i, j, k), j = _mm256_blendv_epi8(j, k, l), k = _mm256_blendv_epi8(k, l, m), l = _mm256_blendv_epi8(l, m, o);
        m = _mm256_blendv_epi8(m, o, q), o = _mm256_blendv_epi8(o, q, r), q = _mm256_blendv_epi8(q, r, a);
        r = _mm256_blendv_epi8(_mm256_sub_epi8(r, t), a, b);
        a = _mm256_xor_si256(a, _mm256_srli_epi32(t, 3));
    }
    p[0] = a, p[1] = b, p[2] = c, p[3] = d, p[4] = e, p[5] = f, p[6] = g, p[7] = h;
    p[8] = i, p[9] = j, p[10] = k, p[11] = l, p[12] = m, p[13] = o, p[14] = q, p[15] = r;
}
N static __m256i get(const u8 *p) { return _mm256_loadu_si256((const __m256i *)p); }
/* blendv whose second operand never got a value, on a way never gone */
N static __m256i blended(const u8 *p, int never)
{
    __m256i m = get(p + 1), a = get(p + 40);
    m = _mm256_add_epi8(m, a);
    a = _mm256_xor_si256(a, get(p + 77));
    if (never) {
        __m256i u;
        a = _mm256_blendv_epi8(a, u, m);
        a = _mm256_xor_si256(a, get(p + 7));
    }
    return _mm256_add_epi8(a, m);
}
static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
#define SAY(T, x) do { T v_ = (x); printf("%s %llx\n", #x, (unsigned long long)hash(&v_, sizeof v_)); } while (0)
int main(void)
{
    static float f[16]; static double d[16]; static int w[16]; static _Alignas(64) __m512 x[8]; static __m256i y[16]; static u8 t[128];
    for (int i = 0; i < 16; i++) f[i] = i * 3, d[i] = i * 5, w[i] = i * 7;
    for (int i = 0; i < 8; i++) x[i] = _mm512_set1_ps(i + 1);
    for (int i = 0; i < 512; i++) ((u8 *)y)[i] = i * 73 >> 2;
    for (int i = 0; i < 128; i++) t[i] = i * 37;
    SAY(__m512, known_f(_mm512_loadu_ps(f), 3, f)); SAY(__m512d, known_d(_mm512_loadu_pd(d), 3, d)); SAY(__m512i, known_i(_mm512_loadu_si512(w), 3, w));
    SAY(__m256, known_y(_mm256_loadu_ps(f), 5, f));
    known_loop(x, 2, f, 8); printf("%llx\n", (unsigned long long)hash(x, sizeof x));
    ones(y, 5); printf("%llx\n", (unsigned long long)hash(y, sizeof y));
    SAY(__m256i, blended(t, 0));
    return 0;
}
