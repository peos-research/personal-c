/* xmm15 allocated (PECC-IR.md IR.13, -fopt-irregs): floating values
   that need all 14 xmm registers the allocator has (xmm2-xmm15), loops
   whose edges move them around in cycles (each value into the next one's
   register: no free register for the cycle, xmm15 a value's), two
   swapped each round, values across calls, and vector code under the
   same pressure: 256-bit values spilled and moved slot to slot (through
   ymm15), blends by a mask in a slot, shifts of a spilled vector. The
   expected output is gcc's (-ffp-contract=off). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

static uint64_t bits(double d)
{
    uint64_t u;
    memcpy(&u, &d, sizeof u);
    return u;
}

__attribute__((noinline)) static double press(const double *p)
{
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8];
    double j = p[9], k = p[10], l = p[11], m = p[12], n = p[13], o = p[14], q = p[15], r = p[16];
    for (int t = 0; t < 10; t++) {
        a += b * c; b += c * d; c += d * e; d += e * f; e += f * g; f += g * h; g += h * i; h += i * j;
        i += j * k; j += k * l; k += l * m; l += m * n; m += n * o; n += o * q; o += q * r; q += r * a;
        r += a * b;
    }
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + q + r;
}

/* fourteen values rotated each round: the back edge's moves one cycle */
__attribute__((noinline)) static double rotate(const double *p, int rounds)
{
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8];
    double j = p[9], k = p[10], l = p[11], m = p[12], n = p[13], t;
    for (int s = 0; s < rounds; s++) {
        t = a;
        a = b; b = c; c = d; d = e; e = f; f = g; g = h; h = i; i = j; j = k; k = l; l = m; m = n;
        n = t * 0.5 + 1.0;
    }
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + 9 * i + 10 * j + 11 * k + 12 * l
        + 13 * m + 14 * n;
}

/* pairs swapped (two cycles of two), the rest live through */
__attribute__((noinline)) static double swaps(const double *p, int rounds)
{
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8];
    double j = p[9], k = p[10], l = p[11], m = p[12], n = p[13], t;
    for (int s = 0; s < rounds; s++) {
        t = a; a = n; n = t;
        t = b; b = m + 0.25; m = t;
        c += d * 0.5; e -= f; g *= 1.0001; h += i; j -= k * 0.125; l += c;
    }
    return a - b + c - d + e - f + g - h + i - j + k - l + m - n;
}

__attribute__((noinline)) static double ext(double x) { return x * 3.0 - 1.0; }

/* values live across calls next to ones made between them */
__attribute__((noinline)) static double across(const double *p)
{
    double a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7];
    double x = ext(a + b);
    double y = ext(c * d + x);
    double z = a * b + c * d + e * f + g * h;
    double w = (a - h) * (b - g) * (c - f) * (d - e);
    return ext(x + y) + z * w + ext(z - w) + a + h;
}

__attribute__((noinline)) static uint64_t vpress(const uint8_t *src, int rounds)
{
    __m256i v0 = _mm256_loadu_si256((const __m256i *)src), v1 = _mm256_loadu_si256((const __m256i *)(src + 32));
    __m256i v2 = _mm256_loadu_si256((const __m256i *)(src + 64)), v3 = _mm256_loadu_si256((const __m256i *)(src + 96));
    __m256i v4 = _mm256_add_epi32(v0, v1), v5 = _mm256_xor_si256(v1, v2), v6 = _mm256_sub_epi16(v2, v3);
    __m256i v7 = _mm256_or_si256(v3, v0), v8 = _mm256_add_epi8(v4, v5), v9 = _mm256_add_epi64(v6, v7);
    __m256i va = _mm256_xor_si256(v8, v9), vb = _mm256_add_epi32(v0, v9), vc = _mm256_sub_epi32(v1, v8);
    __m256i vd = _mm256_and_si256(v2, v7), ve = _mm256_add_epi16(v3, v6), vf = _mm256_max_epu8(v4, v5);
    __m256i vg = _mm256_min_epu8(va, vb), vh = _mm256_add_epi8(vc, vd), mask;
    for (int r = 0; r < rounds; r++) {
        __m256i t = v0;
        v0 = _mm256_add_epi32(v1, vh); v1 = v2; v2 = _mm256_xor_si256(v3, vg); v3 = v4; v4 = v5;
        v5 = _mm256_srli_epi32(v6, 1); v6 = v7; v7 = _mm256_slli_epi64(v8, 3); v8 = v9; v9 = va;
        va = _mm256_add_epi8(vb, t); vb = vc; vc = vd; vd = _mm256_sub_epi16(ve, vf); ve = vf;
        vf = vg; vg = vh; vh = _mm256_shuffle_epi32(t, 0x1b);
        mask = _mm256_cmpgt_epi8(v0, v9);
        v9 = _mm256_blendv_epi8(v9, vc, mask);
    }
    __m256i s = _mm256_add_epi64(_mm256_add_epi64(_mm256_add_epi64(v0, v1), _mm256_add_epi64(v2, v3)),
                                 _mm256_add_epi64(_mm256_add_epi64(v4, v5), _mm256_add_epi64(v6, v7)));
    s = _mm256_xor_si256(s, _mm256_add_epi64(_mm256_add_epi64(_mm256_add_epi64(v8, v9), _mm256_add_epi64(va, vb)),
                                             _mm256_add_epi64(_mm256_add_epi64(vc, vd), _mm256_add_epi64(ve, vf))));
    s = _mm256_add_epi64(s, _mm256_sub_epi64(vg, vh));
    return (uint64_t)_mm256_extract_epi64(s, 0) ^ (uint64_t)_mm256_extract_epi64(s, 1) * 3
        ^ (uint64_t)_mm256_extract_epi64(s, 2) * 5 ^ (uint64_t)_mm256_extract_epi64(s, 3) * 7;
}

int main(void)
{
    double p[17];
    uint8_t src[128];
    int i;
    for (i = 0; i < 17; i++)
        p[i] = 0.01 * (i + 1) - 0.003 * (i * i);
    for (i = 0; i < 128; i++)
        src[i] = (uint8_t)(i * 37 + 11);
    printf("press %016llx\n", (unsigned long long)bits(press(p)));
    for (i = 0; i < 30; i += 7)
        printf("rotate %d %016llx\n", i, (unsigned long long)bits(rotate(p, i)));
    for (i = 0; i < 30; i += 5)
        printf("swaps %d %016llx\n", i, (unsigned long long)bits(swaps(p, i)));
    printf("across %016llx\n", (unsigned long long)bits(across(p)));
    for (i = 0; i < 20; i += 3)
        printf("vpress %d %016llx\n", i, (unsigned long long)vpress(src, i));
    return 0;
}
