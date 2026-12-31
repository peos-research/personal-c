/* Thread-local variables of every class as operands (integers, floats, vectors of 128 and 256 bits, prefetches);
 * vectors passed on the stack; the stack's own registers read; scalar minimum and maximum beside a comparison. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#if defined(__SSE4_1__)
#include <immintrin.h>
#else
#include <emmintrin.h>
#endif
#define N __attribute__((noinline))
typedef uint64_t u64; typedef uint32_t u32; typedef int32_t i32; typedef uint16_t u16; typedef uint8_t u8;
static _Thread_local int ti; static _Thread_local u64 tq; static _Thread_local float tf; static _Thread_local double td; static _Thread_local u8 tb[64];
static _Thread_local __m128i t128; static _Thread_local __m128 tps;
N static u64 frame(void) { return (u64)__builtin_frame_address(0) & 1; }
N static u64 stackp(int n) { char *p = __builtin_alloca(n); p[0] = 5; char q[n]; q[n - 1] = 3; return p[0] + q[n - 1] + ((u64)p & 7); }
N static u64 spreg(void) { u64 sp; __asm__("mov %%rsp, %0" : "=r"(sp)); return sp & 7; }
N static u64 tls(int i)
{
    __builtin_prefetch(&ti); __builtin_prefetch(&tb[i]);
    int *p = &ti;
    *p += i;
    tb[i & 63] ^= i;
    tq = __builtin_bswap64(tq) + __builtin_popcountll(tq) + __builtin_ctzll(tq | 1);
    tf += tf * 3 + ti;
    td = __builtin_sqrt(td + tf);
    return ti + tq + (u64)td + tb[(i + 1) & 63] + (ti == i ? tq : 7) + (ti < i) + (td > tf ? 3 : 4);
}
N static __m128i tls128(__m128i a)
{
    t128 = _mm_add_epi32(t128, a), tps = _mm_add_ps(tps, _mm_set1_ps(tf));
    return _mm_xor_si128(t128, _mm_castps_si128(_mm_mul_ps(tps, _mm_load_ss(&tf))));
}
N static __m128 sse(__m128 a, __m128 b) { return _mm_add_ps(_mm_min_ss(a, b), _mm_max_ps(_mm_andnot_ps(a, b), _mm_cmpeq_ss(a, b))); }
N static __m128d ssed(__m128d a, __m128d b) { return _mm_add_pd(_mm_min_sd(a, b), _mm_max_pd(a, _mm_cmpeq_sd(a, b))); }
N static __m128 cvt(__m128d a, __m128 b) { return _mm_add_ss(_mm_cvtpd_ps(a), _mm_cvtsd_ss(b, a)); }
N static __m128d cvt2(__m128 a, const float *f, const double *d) { return _mm_add_sd(_mm_cvtps_pd(a), _mm_cvtss_sd(_mm_load_sd(d), _mm_load_ss(f))); }
N static double mm(double a, double b) { return a < b ? a : b; }
N static float mmf(float a, float b) { return a > b ? a : b; }
static inline int pick(int k, int x)
{
    switch (k) {
    case 0: return x;
    case 1: return x * 3;
    case 2: return x ^ 5;
    case 3: return x + 9;
    case 4: return -x;
    case 5: return x >> 1;
    case 6: return 77;
    case 7: return x & 9;
    default: return 1;
    }
}
N static int picks(int x) { int k = 3; if (x > 3) x++; for (int i = 0; i < 2; i++) k += 1; return pick(k, x) + pick(4, x) + pick(k & 1, x); }
N static u16 swap16(u16 x) { return __builtin_bswap16(x) + (u16)__builtin_clz(x | 1) + (u16)__builtin_popcount(x); }
N static short sdiv(short a, short b) { return a / b + a % b; }
N static u8 cdiv(u8 a, u8 b) { return a / b + a % b; }

static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
#define SAY(T, x) do { T v_ = (x); printf("%s %llx\n", #x, (unsigned long long)hash(&v_, sizeof v_)); } while (0)

#ifdef __AVX2__
static _Thread_local __m256i t256; static _Thread_local __m256 tp256; static _Thread_local __m256d td256;
typedef __m256i V;
N static V tls256(V a)
{
    t256 = _mm256_add_epi32(t256, a);
    return _mm256_xor_si256(_mm256_add_epi32(_mm256_broadcastsi128_si256(t128), _mm256_set1_epi32(ti)), _mm256_add_epi8(_mm256_set1_epi8(tb[3]), _mm256_cvtepu8_epi16(t128)));
}
N static V tlsop(V a, V b) { a = _mm256_xor_si256(a, t256); a = _mm256_shuffle_epi8(a, t256); a = _mm256_sub_epi32(b, a); return _mm256_blendv_epi8(a, t256, b); }
N static __m256 tlsf(__m256 a) { tp256 = _mm256_sub_ps(a, tp256); return _mm256_add_ps(_mm256_mul_ps(a, _mm256_broadcast_ss(&tf)), _mm256_broadcast_ps(&tps)); }
N static __m256d tlsd(__m256d a) { td256 = _mm256_fmadd_pd(a, a, td256); return _mm256_mul_pd(_mm256_sqrt_pd(td256), _mm256_broadcast_sd(&td)); }
N static V many(V a, V b, V c, V d, V e, V f, V g, V h, V i, V j, V k)
{
    (void)c, (void)d, (void)e, (void)f, (void)g;
    return _mm256_add_epi8(_mm256_xor_si256(i, _mm256_blendv_epi8(a, j, k)),
                           _mm256_add_epi8(_mm256_cvtepu8_epi16(_mm256_castsi256_si128(k)), _mm256_xor_si256(h, _mm256_inserti128_si256(b, _mm256_castsi256_si128(i), 1))));
}
N static V callmany(V a, const V *p)
{
    return many(a, a, _mm256_loadu_si256(p), a, a, a, a, _mm256_loadu_si256(p + 1), _mm256_loadu_si256(p + 2), _mm256_add_epi8(a, a),
                _mm256_broadcastsi128_si256(_mm_loadu_si128((const __m128i *)p)));
}
N static int bits(V a, __m128i b)
{
    return _mm256_movemask_epi8(a) / 2 + _mm_cvtsi128_si32(b) / 4 + _mm_extract_epi16(b, 3) + _mm_extract_epi8(b, 3) + _mm256_extract_epi32(a, 5) / 4
        + _mm_testz_si128(b, b) + _mm256_testc_si256(a, a);
}
static void wide(void)
{
    static u8 m[128];
    for (int i = 0; i < 128; i++) m[i] = i * 91 >> 2;
    V a = _mm256_loadu_si256((const V *)m), b = _mm256_loadu_si256((const V *)(m + 40));
    SAY(V, tls256(a)); SAY(V, tls256(b)); SAY(V, tlsop(a, b));
    SAY(__m256, tlsf(_mm256_set1_ps(2.5f))); SAY(__m256, tlsf(tp256)); SAY(__m256d, tlsd(_mm256_set1_pd(3))); SAY(__m256d, tlsd(_mm256_set1_pd(5)));
    SAY(V, callmany(a, (const V *)(m + 7))); printf("%d\n", bits(a, _mm256_castsi256_si128(b)));
}
#else
#define wide() ((void)0)
#endif

int main(void)
{
    printf("%llu %llu %llu\n", (unsigned long long)frame(), (unsigned long long)stackp(9), (unsigned long long)spreg());
    tq = 0x123456789abcdefull, tf = 0.25f, td = 2;
    for (int i = 0; i < 4; i++)
        printf("%llx %d %d %d %d %g %g\n", (unsigned long long)tls(i + 3), picks(i * 2), swap16(i * 999), sdiv(77 - i * 40, 5), cdiv(99, i + 1), mm(i, 2), mmf(3, i * 2));
    __m128 x = _mm_setr_ps(1, 2, 3, 4), y = _mm_setr_ps(1, 8, -2, 3); __m128d z = _mm_setr_pd(5, 7);
    float f = 1.5f; double d = 9;
    SAY(__m128i, tls128(_mm_set1_epi32(77))); SAY(__m128i, tls128(_mm_set1_epi32(5)));
    SAY(__m128, _mm_and_ps(sse(x, y), _mm_castsi128_ps(_mm_setr_epi32(0, -1, -1, -1)))); SAY(__m128, cvt(z, x)); SAY(__m128d, cvt2(x, &f, &d));
    SAY(__m128d, _mm_unpackhi_pd(ssed(z, _mm_set1_pd(2)), z));
    wide();
    return 0;
}
