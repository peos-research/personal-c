/* Vector code in the IR (PECC-IR.md IR.15, -fopt-irvex): intrinsics of
   SSE2 to AVX2 and FMA lifted (vector locals made values, a load read
   once made the operation's memory operand), zero and all-ones idioms,
   the low 32 bits of a vector stored and read as an int, a shift by an
   immediate of a spilled vector, blends by a mask register, extracts and
   inserts, a helper of vector code inlined into a caller with none */
#include <stdio.h>
#include <stdint.h>
#include <immintrin.h>

static uint8_t pic[64 * 64];

static uint64_t sad(void)
{
    uint64_t best = UINT64_MAX, all = 0;
    const uint8_t *ref = pic + 20 * 64 + 24;
    int dy, dx, r;
    for (dy = -4; dy < 4; dy++)
        for (dx = -4; dx < 4; dx++) {
            const uint8_t *c = ref + dy * 64 + dx;
            __m128i acc = _mm_setzero_si128();
            for (r = 0; r < 16; r++) {
                __m128i a = _mm_loadu_si128((const __m128i *)(ref + r * 64));
                __m128i b = _mm_loadu_si128((const __m128i *)(c + r * 64));
                acc = _mm_add_epi64(acc, _mm_sad_epu8(a, b));
            }
            acc = _mm_add_epi64(acc, _mm_srli_si128(acc, 8));
            uint64_t s = (uint32_t)_mm_cvtsi128_si32(acc);
            all += s * (uint64_t)(dy + 9) ^ (uint64_t)(dx + 9);
            if (s < best)
                best = s;
        }
    return best << 32 ^ all;
}

static uint64_t filter(void)
{
    __m256i sum = _mm256_setzero_si256(), ones = _mm256_cmpeq_epi32(sum, sum);
    __m256i f = _mm256_set1_epi16((int16_t)(36 | 108 << 8)), rnd = _mm256_set1_epi16(16384);
    int y;
    for (y = 0; y < 32; y++) {
        __m256i a0 = _mm256_loadu_si256((const __m256i *)(pic + y * 64));
        __m256i a1 = _mm256_loadu_si256((const __m256i *)(pic + y * 64 + 1));
        __m256i lo = _mm256_maddubs_epi16(_mm256_unpacklo_epi8(a0, a1), f);
        __m256i hi = _mm256_maddubs_epi16(_mm256_unpackhi_epi8(a0, a1), f);
        lo = _mm256_srai_epi16(_mm256_mulhrs_epi16(lo, rnd), 1);
        hi = _mm256_slli_epi16(_mm256_mulhrs_epi16(hi, rnd), 2);
        __m256i px = _mm256_packus_epi16(lo, hi);
        px = _mm256_blendv_epi8(px, _mm256_xor_si256(px, ones), _mm256_cmpgt_epi8(px, a0));
        sum = _mm256_add_epi64(sum, _mm256_sad_epu8(px, _mm256_setzero_si256()));
    }
    __m128i s = _mm_add_epi64(_mm256_castsi256_si128(sum), _mm256_extracti128_si256(sum, 1));
    s = _mm_insert_epi32(s, _mm_extract_epi32(s, 0) ^ 0x55, 3);
    return (uint64_t)_mm_cvtsi128_si64(s) * 3 ^ (uint64_t)_mm_extract_epi64(s, 1) ^ (uint64_t)_mm_extract_epi32(s, 3) << 40;
}

static double fma_dot(const double *a, const double *b, int n)
{
    __m256d acc = _mm256_setzero_pd();
    int i;
    for (i = 0; i + 4 <= n; i += 4)
        acc = _mm256_fmadd_pd(_mm256_loadu_pd(a + i), _mm256_loadu_pd(b + i), acc);
    __m128d h = _mm_add_pd(_mm256_castpd256_pd128(acc), _mm256_extractf128_pd(acc, 1));
    h = _mm_hadd_pd(h, h);
    return _mm_cvtsd_f64(h);
}

/* a helper of vector code; its caller has none of its own */
static inline __m128i twist(__m128i v, int k)
{
    v = _mm_shuffle_epi32(v, 0x1b);
    v = _mm_xor_si128(v, _mm_set1_epi32(k));
    return _mm_add_epi32(v, _mm_slli_epi32(v, 3));
}

static uint32_t caller(const uint32_t *in, int n)
{
    uint32_t out[4] = { 0, 0, 0, 0 };
    int i;
    for (i = 0; i + 4 <= n; i += 4) {
        __m128i v = twist(_mm_loadu_si128((const __m128i *)(in + i)), i);
        _mm_storeu_si128((__m128i *)out, _mm_add_epi32(_mm_loadu_si128((const __m128i *)out), v));
    }
    return out[0] ^ out[1] * 3 ^ out[2] * 5 ^ out[3] * 7;
}

int main(void)
{
    double a[40], b[40];
    uint32_t w[64];
    int i;
    for (i = 0; i < (int)sizeof pic; i++)
        pic[i] = (uint8_t)(i * 7 + (i >> 6) * 13);
    for (i = 0; i < 40; i++)
        a[i] = i * 0.25 - 3.0, b[i] = 1.0 / (i + 1);
    for (i = 0; i < 64; i++)
        w[i] = (uint32_t)i * 0x9e3779b9u;
    printf("%016llx %016llx\n", (unsigned long long)sad(), (unsigned long long)filter());
    printf("%.15g %08x\n", fma_dot(a, b, 40), caller(w, 64));
    return 0;
}
