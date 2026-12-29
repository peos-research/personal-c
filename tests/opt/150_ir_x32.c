/* xmm16-31 for values at x86-64-v4 (PECC-IR.md 6): more vectors
   and floating values alive than xmm0-15 hold, with instructions that have
   no EVEX form among them (vblendv, vptest, vmovmsk, the comparisons) and
   calls in between. Each function twice, for x86-64-v3 and v4 (run where
   the CPU has it): the same results */
#include <immintrin.h>
#include <stdio.h>
#include <string.h>

static unsigned h;
static void mix(const void *p, int n)
{
    const unsigned char *c = p;
    while (n--)
        h = h * 31 + *c++;
}
__attribute__((noinline)) static double call(double x) { return x * 0.5; }

#define V(i) __m256i v##i = _mm256_loadu_si256(q + i);
#define S(i) _mm256_storeu_si256(q + i, v##i);
#define ALL24(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13) X(14) X(15) X(16) X(17) \
    X(18) X(19) X(20) X(21) X(22) X(23)
#define R1(a, b, c) a = _mm256_add_epi32(a, b); c = _mm256_xor_si256(c, a); c = _mm256_shuffle_epi8(c, b); \
    a = _mm256_mullo_epi16(a, c); a = _mm256_srli_epi32(a, 3);
#define R2(a, b, c) a = _mm256_sub_epi64(a, b); c = _mm256_andnot_si256(c, a); \
    b = _mm256_blendv_epi8(b, a, _mm256_cmpgt_epi8(c, b)); c = _mm256_or_si256(_mm256_permute4x64_epi64(c, 0x4e), a); \
    a = _mm256_unpacklo_epi16(a, _mm256_sllv_epi32(b, _mm256_srli_epi32(c, 28)));
#define R3(a, b, c) a = _mm256_max_epu8(a, _mm256_srl_epi16(b, _mm256_castsi256_si128(k3))); \
    b = _mm256_madd_epi16(a, _mm256_alignr_epi8(b, c, 5)); c = _mm256_add_epi8(_mm256_cvtepu8_epi16(_mm256_castsi256_si128(c)), b); \
    c = _mm256_inserti128_si256(c, _mm256_extracti128_si256(b, 1), 0);
#define TURN(R, a, b, c) R(v0, v1, v2) R(v3, v4, v5) R(v6, v7, v8) R(v9, v10, v11) R(v12, v13, v14) R(v15, v16, v17) \
    R(v18, v19, v20) R(v21, v22, v23)
#define TURN2(R) R(v1, v2, v3) R(v4, v5, v6) R(v7, v8, v9) R(v10, v11, v12) R(v13, v14, v15) R(v16, v17, v18) \
    R(v19, v20, v21) R(v22, v23, v0)

#define F(i) float f##i = p[i];
#define ALLF(X) ALL24(X) X(24) X(25) X(26) X(27) X(28) X(29) X(30) X(31) X(32) X(33)
#define Q(a, b, c) a = a * 0.25f + c; b = b < a ? b : a; c = b - a / 3.5f;
#define SUMF(i) r = r * 0.75 + f##i;
#define P(i) __m128 x##i = _mm_loadu_ps(p + i);
#define PS(i) _mm_storeu_ps(p + i, x##i);
#define T(a, b, c) a = _mm_add_ps(_mm_mul_ps(a, half), b); b = _mm_unpacklo_ps(b, c); c = _mm_shuffle_ps(c, a, 0x93); \
    a = _mm_min_ps(a, _mm_cvtepi32_ps(_mm_castps_si128(b))); c = _mm_andnot_ps(half, c); b = _mm_max_ss(b, a);

#define BOTH(TARGET, N) \
__attribute__((noinline, target(TARGET))) static void ints##N(__m256i *q, int n) \
{ \
    __m256i k3 = _mm256_set1_epi64x(3); \
    int sum = 0; \
    ALL24(V) \
    for (int i = 0; i < n; i++) { \
        TURN(R1, , , ) TURN2(R1) TURN(R2, , , ) TURN2(R3) \
        sum = sum * 3 + _mm256_movemask_epi8(v7) + _mm256_testz_si256(v3, v9) + _mm256_extract_epi16(v11, 2) \
            + _mm_cvtsi128_si32(_mm256_castsi256_si128(v23)) + _mm_extract_epi32(_mm256_castsi256_si128(v20), 3); \
        v5 = _mm256_insert_epi32(v5, sum, 1); \
        if (i == n / 2) \
            v6 = _mm256_castpd_si256(_mm256_set1_pd(call(sum))); \
    } \
    ALL24(S) \
    mix(&sum, sizeof sum); \
} \
__attribute__((noinline, target(TARGET))) static double floats##N(const float *p, int n) \
{ \
    double r = 0; \
    ALLF(F) \
    for (int i = 0; i < n; i++) { \
        Q(f0, f1, f2) Q(f3, f4, f5) Q(f6, f7, f8) Q(f9, f10, f11) Q(f12, f13, f14) Q(f15, f16, f17) Q(f18, f19, f20) \
        Q(f21, f22, f23) Q(f24, f25, f26) Q(f27, f28, f29) Q(f30, f31, f32) \
        f0 = __builtin_sqrtf(f0 < 0 ? -f0 : f0); f5 = (float)(f5 * 1.5); f7 = (int)f6; f9 = -f9; f33 += (float)i; \
        f10 = f11 > f12 ? f10 : f13; f30 = __builtin_fabsf(f30); f20 = (long long)f19 + f31; \
        if (i == 7) \
            f21 = (float)call(f21); \
    } \
    ALLF(SUMF) \
    return r; \
} \
__attribute__((noinline, target(TARGET))) static void packed##N(float *p, int n) \
{ \
    __m128 half = _mm_set1_ps(0.5f); \
    ALL24(P) \
    for (int i = 0; i < n; i++) { \
        T(x0, x1, x2) T(x3, x4, x5) T(x6, x7, x8) T(x9, x10, x11) T(x12, x13, x14) T(x15, x16, x17) T(x18, x19, x20) \
        T(x21, x22, x23) T(x1, x2, x3) T(x4, x5, x6) T(x16, x17, x18) T(x22, x23, x0) \
        x11 = _mm_add_ps(x11, _mm_set1_ps(p[i])); \
    } \
    ALL24(PS) \
}

BOTH("arch=x86-64-v3", 3)
BOTH("arch=x86-64-v4", 4)

static unsigned run(int v4)
{
    unsigned w[24 * 8], s = 1;
    float p[64];
    double d;
    h = 0;
    for (int i = 0; i < 24 * 8; i++)
        w[i] = s = s * 1103515245 + 12345;
    for (int i = 0; i < 64; i++)
        p[i] = i * 0.37f - 4;
    (v4 ? ints4 : ints3)((__m256i *)w, 60);
    mix(w, sizeof w);
    d = (v4 ? floats4 : floats3)(p, 40);
    mix(&d, sizeof d);
    (v4 ? packed4 : packed3)(p, 30);
    mix(p, sizeof p);
    return h;
}

int main(void)
{
    unsigned a = run(0), b = __builtin_cpu_supports("x86-64-v4") ? run(1) : a;
    printf("%08x %s\n", a, a == b ? "same" : "differ");
    return 0;
}
