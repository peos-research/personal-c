/* The lifter on VEX code (PECC-IR.md IR.14, IR.15, -fopt-irvex): the
   code generator's scalar floating point in VEX forms beside intrinsics'
   vector code in one function (its moves, fabs, the sign's xor and the
   conversions float to double: instructions that are vector ones too,
   their results read only as scalars, xv_lanewise), vmovd of 32 bits
   from and to memory in the two-byte VEX prefix (its W 0: four bytes, the
   lane above zero), functions of a target with AVX2 in a file of any
   level, copies of a constant size in a function keeping 256-bit values
   (ymm moves, no vzeroupper between). The expected output is gcc's. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

__attribute__((noinline)) static float keepf(float x) { return x; }

/* vector code and scalar floats mixed */
__attribute__((noinline, target("avx2,fma"))) static float mixed(const float *p, int n, float bias)
{
    __m128 acc = _mm_setzero_ps();
    float s = bias, t = -bias;
    double d = 0;
    int i;
    for (i = 0; i + 4 <= n; i += 4) {
        __m128 v = _mm_loadu_ps(p + i);
        acc = _mm_add_ps(acc, _mm_mul_ps(v, v));
        s = __builtin_fabsf(s - p[i]) + t;
        t = -t * 0.5f + (float)i;
        d += (double)s * 0.25;
    }
    acc = _mm_add_ps(acc, _mm_shuffle_ps(acc, acc, 0x4e));
    acc = _mm_add_ps(acc, _mm_shuffle_ps(acc, acc, 1));
    return _mm_cvtss_f32(acc) + s + t + (float)d;
}

/* vmovd from memory: the lane above it zero */
__attribute__((noinline, target("avx2"))) static uint64_t movd(const int *p, int *q)
{
    __m128i v = _mm_cvtsi32_si128(p[1]);
    __m128i w = _mm_add_epi32(v, _mm_set1_epi32(3));
    *q = _mm_cvtsi128_si32(w);
    return (uint64_t)_mm_cvtsi128_si64(w);
}

/* 256-bit values kept, a copy between them */
struct blk { unsigned char b[96]; };

__attribute__((noinline, target("avx2"))) static uint32_t keep256(struct blk *d, const struct blk *s, const uint8_t *p)
{
    __m256i a = _mm256_loadu_si256((const __m256i *)p);
    __m256i b = _mm256_loadu_si256((const __m256i *)(p + 32));
    uint32_t r;
    *d = *s;
    memcpy(d->b + 40, p + 7, 48);
    a = _mm256_add_epi8(a, b);
    r = (uint32_t)_mm256_movemask_epi8(a);
    return r ^ d->b[95] ^ (uint32_t)d->b[41] << 8;
}

int main(void)
{
    float f[64];
    int ints[4] = { 5, -9, 7, 1 }, out = 0;
    uint8_t bytes[128];
    struct blk x, y;
    int i;
    for (i = 0; i < 64; i++)
        f[i] = (float)((i * 7) % 13) * 0.375f - 2.0f;
    for (i = 0; i < 128; i++)
        bytes[i] = (uint8_t)(i * 29 + 1);
    for (i = 0; i < 96; i++)
        y.b[i] = (unsigned char)(i * 3), x.b[i] = 0;
    printf("mixed %a %a\n", (double)mixed(f, 64, keepf(1.5f)), (double)mixed(f + 1, 37, keepf(-0.25f)));
    {
        unsigned long long m = movd(ints, &out);
        uint32_t k = keep256(&x, &y, bytes);
        printf("movd %llx %d\n", m, out);
        printf("keep256 %x %u %u\n", k, x.b[0] + x.b[39], x.b[87] + x.b[88]);
    }
    return 0;
}
