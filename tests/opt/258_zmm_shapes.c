/* AVX-512 (x86-64-v4 only): one element of memory repeated for several operations, or known from the store before;
 * all ones in one of the upper 16 registers; loops whose lanes negate, invert, rotate, choose 32 bits for a sum of 64. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>
typedef unsigned long long u64; typedef unsigned u32; typedef uint16_t u16; typedef uint8_t u8;
#define N __attribute__((noinline))
static u64 seed = 77;
N static u64 get(void) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return seed >> 7; }
static u64 hash(const void *p, size_t n) { u64 h = 7; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }

N static u64 repeated(const int *p, const long long *q, const float *f, const double *d)
{
    __m512i a = _mm512_loadu_si512(p), b = _mm512_loadu_si512(q); __m512 x = _mm512_loadu_ps(f); __m512d y = _mm512_loadu_pd(d);
    __m512i v[8];
    v[0] = _mm512_add_epi32(a, _mm512_set1_epi32(p[3])), v[1] = _mm512_xor_si512(_mm512_mullo_epi32(a, _mm512_set1_epi32(p[3])), _mm512_sub_epi32(b, _mm512_set1_epi32(p[3])));
    v[2] = _mm512_add_epi64(b, _mm512_set1_epi64(q[5])), v[3] = _mm512_sub_epi64(a, _mm512_set1_epi64(q[5]));
    v[4] = _mm512_castps_si512(_mm512_add_ps(x, _mm512_set1_ps(f[2]))), v[5] = _mm512_castps_si512(_mm512_mul_ps(x, _mm512_set1_ps(f[2])));
    v[6] = _mm512_castpd_si512(_mm512_add_pd(y, _mm512_set1_pd(d[1]))), v[7] = _mm512_castpd_si512(_mm512_mul_pd(y, _mm512_set1_pd(d[1])));
    return hash(v, sizeof v);
}
N static u64 stored(float *f, double *d, float s, double t)
{
    f[1] = s + 1, d[1] = t * 2;
    __m512 x = _mm512_mul_ps(_mm512_loadu_ps(f), _mm512_set1_ps(f[1])); __m512d y = _mm512_sub_pd(_mm512_loadu_pd(d), _mm512_set1_pd(d[1]));
    return hash(&x, 64) ^ hash(&y, 64);
}
N static u64 ones_high(const u8 *p)
{
    __m256i v[30], o;
#define Y(k) _mm256_loadu_si256((const __m256i *)(p + 9 * (k)))
    __m256i a = Y(0), b = Y(1), c = Y(2), d = Y(3), e = Y(4), f = Y(5), g = Y(6), h = Y(7), i = Y(8), j = Y(9), k = Y(10), l = Y(11), m = Y(12), n = Y(13), q = Y(14), r = Y(15), s = Y(16), t = Y(17), u = Y(18), w = Y(19), x = Y(20);
    for (int z = 0; z < 3; z++) {
        a = _mm256_add_epi8(a, b), b = _mm256_xor_si256(b, c), c = _mm256_add_epi8(c, d), d = _mm256_xor_si256(d, e), e = _mm256_add_epi8(e, f), f = _mm256_xor_si256(f, g), g = _mm256_add_epi8(g, h);
        h = _mm256_xor_si256(h, i), i = _mm256_add_epi8(i, j), j = _mm256_xor_si256(j, k), k = _mm256_add_epi8(k, l), l = _mm256_xor_si256(l, m), m = _mm256_add_epi8(m, n), n = _mm256_xor_si256(n, q);
        q = _mm256_add_epi8(q, r), r = _mm256_xor_si256(r, s), s = _mm256_add_epi8(s, t), t = _mm256_xor_si256(t, u), u = _mm256_add_epi8(u, w), w = _mm256_xor_si256(w, x), x = _mm256_add_epi8(x, a);
    }
    o = _mm256_cmpeq_epi32(a, a);
    v[0] = a, v[1] = b, v[2] = c, v[3] = d, v[4] = e, v[5] = f, v[6] = g, v[7] = h, v[8] = i, v[9] = j, v[10] = k, v[11] = l, v[12] = m, v[13] = n, v[14] = q, v[15] = r, v[16] = s, v[17] = t, v[18] = u, v[19] = w, v[20] = x, v[21] = o;
    v[22] = _mm256_sub_epi8(a, o), v[23] = _mm256_andnot_si256(b, o);
    return hash(v, 24 * 32);
}

/* loops */
#define M 200
static u32 v0[M], v1[M]; static int w0[M]; static u16 h0[M], h1[M]; static u64 q0[M], q1[M]; static u8 b0[M];
N static void inverted(int n) { for (int i = 0; i < n; i++) v0[i] = _andn_u32(v0[i], v1[i]); }
N static void inverted64(int n) { for (int i = 0; i < n; i++) q0[i] = _andn_u64(q0[i], q1[i]); }
N static void lowest(int n) { for (int i = 0; i < n; i++) v0[i] = _blsi_u32(v1[i]); }
N static void lowest64(int n) { for (int i = 0; i < n; i++) q0[i] = _blsi_u64(q1[i]) + 1; }
N static u32 lowest_sum(int n) { u32 s = 0; for (int i = 0; i < n; i++) s += _blsi_u32(v1[i]) ^ _andn_u32(v0[i], 0xffff); return s; }
N static void rotated(int n) { for (int i = 0; i < n; i++) h0[i] = __builtin_rotateleft16(h1[i], 5); }
N static void rotated2(int n) { for (int i = 0; i < n; i++) h0[i] = (u16)(__builtin_rotateright16(h1[i], 3) + __builtin_bswap16(h0[i])); }
N static void rotated3(int n) { for (int i = 0; i < n; i++) v0[i] = __builtin_rotateleft16(h1[i], 7) + 1u; }
N static u64 chosen(int n) { u64 s = 0; for (int i = 0; i < n; i++) s += (u32)__builtin_ffs((int)v1[i]); return s; }
N static u64 chosen2(int n) { u64 s = 0; for (int i = 0; i < n; i++) s ^= (u64)__builtin_ffsll((long long)q1[i]) + v1[i]; return s; }
N static void chosen3(int n) { for (int i = 0; i < n; i++) q0[i] = (u32)__builtin_ffs((int)v1[i]) * 3ull; }
N static int tested(int n) { int c = 0; for (int i = 0; i < n; i++) if (v0[i] & v1[i]) c++; return c; }
N static void tested2(int n) { for (int i = 0; i < n; i++) if (v0[i] & v1[i]) w0[i] = 7; }
N static void tested3(int n) { for (int i = 0; i < n; i++) w0[i] = (v0[i] & v1[i]) ? v0[i] : w0[i] + 1; }
N static void tested4(int n) { for (int i = 0; i < n; i++) if (!(q0[i] & q1[i])) q0[i] += 7; }
N static int tested5(int n) { int c = 0; for (int i = 0; i < n; i++) { u64 x = q0[i] & q1[i]; if (x) c += 3; } return c; }
static void fill(void) { seed = 5; for (int i = 0; i < M; i++) v0[i] = (u32)(get() & get() & get()), v1[i] = (u32)(get() & get() & get()), w0[i] = (int)(get() & 255), h0[i] = (u16)get(), h1[i] = (u16)get(), q0[i] = get() & get() & get() & get() & get() & get(), q1[i] = get() & get() & get() & get() & get() & get() & get(), b0[i] = (u8)get(); }
static u64 all(void) { return hash(v0, sizeof v0) ^ hash(w0, sizeof w0) * 3 ^ hash(h0, sizeof h0) * 5 ^ hash(q0, sizeof q0) * 7; }
#define DO(x) fill(), x, printf("%s %d %llx\n", #x, n, all())
#define VAL(x) fill(), printf("%s %d %llx\n", #x, n, (u64)(x))

int main(void)
{
    static int p[32]; static long long q[32]; static float f[32]; static double d[32]; static u8 in[512];
    for (int i = 0; i < 32; i++) p[i] = (int)get(), q[i] = (long long)get(), f[i] = (float)(int)(get() & 1023) / 4, d[i] = (double)(int)(get() & 65535) / 8;
    for (int i = 0; i < 512; i++) in[i] = (u8)get();
    for (int i = 0; i < 3; i++) {
        printf("%llx", repeated(p + i, q + i, f + i, d + i));
        printf(" %llx", stored(f + i, d + i, i, i));
        printf(" %llx\n", ones_high(in + i));
    }
    static const int counts[] = { 0, 1, 15, 16, 33, 64, 131, 200 };
    for (int k = 0; k < 8; k++) {
        int n = counts[k];
        DO(inverted(n)); DO(inverted64(n)); DO(lowest(n)); DO(lowest64(n)); VAL(lowest_sum(n)); DO(rotated(n)); DO(rotated2(n)); DO(rotated3(n));
        VAL(chosen(n)); VAL(chosen2(n)); DO(chosen3(n)); VAL(tested(n)); DO(tested2(n)); DO(tested3(n)); DO(tested4(n)); VAL(tested5(n));
    }
    return 0;
}
