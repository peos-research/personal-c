/* A function whose only vector instructions are those a scalar has too (a call's vector with a zero one, no
 * vector in memory): each of the four lanes counts. At x86-64 and x86-64-v2 these are the instructions of SSE. */
#include <immintrin.h>
#include <stdio.h>
typedef unsigned int u32;
typedef unsigned long u64;
static __m128 vf[2];
static __m128d vd[2];
static __m128i vi[2];
static int at;
static int calls;
#define FAR __attribute__((noinline, noclone))
FAR __m128 gf(void) { calls++; return vf[at]; }
FAR __m128d gd(void) { calls++; return vd[at]; }
FAR __m128i gi(void) { calls++; return vi[at]; }
FAR void take(__m128 v)
{
    u32 u[4];
    __builtin_memcpy(u, &v, 16);
    printf(" %08x %08x %08x %08x", u[0], u[1], u[2], u[3]);
}
#define F(name, e) FAR __m128 name(void) { return e; }
#define D(name, e) FAR __m128d name(void) { return e; }
#define I(name, e) FAR __m128i name(void) { return e; }
F(f0, _mm_andnot_ps(gf(), _mm_setzero_ps()))
F(f1, _mm_and_ps(gf(), _mm_setzero_ps()))
F(f2, _mm_or_ps(gf(), _mm_setzero_ps()))
F(f3, _mm_xor_ps(gf(), _mm_setzero_ps()))
F(f4, _mm_min_ss(gf(), _mm_setzero_ps()))
F(f5, _mm_max_ss(gf(), _mm_setzero_ps()))
F(f6, _mm_add_ss(gf(), _mm_setzero_ps()))
F(f7, _mm_sub_ss(_mm_setzero_ps(), gf()))
F(f8, _mm_mul_ss(gf(), _mm_setzero_ps()))
F(f9, _mm_sqrt_ss(gf()))
F(f10, _mm_move_ss(gf(), _mm_setzero_ps()))
F(f11, _mm_move_ss(_mm_setzero_ps(), gf()))
F(f12, gf())
F(f13, _mm_cvtsi32_ss(gf(), 5))
F(f14, _mm_cvtpd_ps(gd()))
F(f15, _mm_andnot_ps(_mm_setzero_ps(), gf()))
F(f16, _mm_unpacklo_ps(gf(), _mm_setzero_ps()))
F(f17, _mm_castsi128_ps(_mm_xor_si128(gi(), _mm_setzero_si128())))
F(f18, _mm_div_ss(gf(), _mm_set_ss(4)))
D(d0, _mm_min_sd(gd(), _mm_setzero_pd()))
D(d1, _mm_max_sd(gd(), _mm_setzero_pd()))
D(d2, _mm_andnot_pd(_mm_setzero_pd(), gd()))
D(d3, _mm_or_pd(gd(), _mm_setzero_pd()))
D(d4, _mm_xor_pd(gd(), _mm_setzero_pd()))
D(d5, _mm_add_sd(gd(), _mm_setzero_pd()))
D(d6, _mm_sqrt_sd(_mm_setzero_pd(), gd()))
D(d7, _mm_move_sd(gd(), _mm_setzero_pd()))
D(d8, _mm_move_sd(_mm_setzero_pd(), gd()))
D(d9, _mm_cvtps_pd(gf()))
D(d10, _mm_cvtss_sd(gd(), _mm_setzero_ps()))
D(d11, _mm_cvtsi32_sd(gd(), 7))
D(d12, _mm_unpacklo_pd(gd(), _mm_setzero_pd()))
D(d13, gd())
I(i0, gi())
I(i1, _mm_move_epi64(gi()))
I(i2, _mm_or_si128(gi(), _mm_setzero_si128()))
I(i3, _mm_andnot_si128(_mm_setzero_si128(), gi()))
FAR void pass(void) { take(gf()); }
FAR void passor(void) { take(_mm_or_ps(gf(), _mm_setzero_ps())); }
FAR void passss(void) { take(_mm_add_ss(gf(), _mm_setzero_ps())); }
/* (the same with vectors in memory too) */
FAR __m128 both(__m128 a, __m128 b) { return _mm_move_ss(a, b); }
FAR __m128 four(__m128 a, float b) { return _mm_cvtsi32_ss(_mm_mul_ss(a, _mm_set_ss(b)), (int)b); }
FAR void given(__m128 a, __m128 b) { take(_mm_move_ss(a, b)); take(_mm_cvtsi32_ss(b, 9)); }
FAR void two(void) { __m128 a = gf(), b = _mm_move_ss(a, _mm_setzero_ps()); take(b); take(a); }
FAR void sums(float x) { take(_mm_add_ss(gf(), _mm_mul_ss(gf(), _mm_set_ss(x)))); take(_mm_cvtsi32_ss(_mm_setzero_ps(), (int)x)); }
/* (and with no vector in memory, a call or a return) */
#define Z _mm_setzero_ps()
#define N _mm_cvtsi32_ss(Z, n)
FAR float least(int n) { return _mm_cvtss_f32(_mm_min_ss(N, Z)); }
FAR float most(int n) { return _mm_cvtss_f32(_mm_max_ss(N, Z)); }
FAR float andnot(int n) { return _mm_cvtss_f32(_mm_andnot_ps(Z, N)); }
FAR double wider(int n) { return _mm_cvtsd_f64(_mm_cvtps_pd(N)); }
FAR float narrower(int n) { return _mm_cvtss_f32(_mm_cvtpd_ps(_mm_cvtsi32_sd(_mm_setzero_pd(), n))); }
FAR int compare(void) { return _mm_ucomieq_ss(gf(), _mm_setzero_ps()) + 2 * _mm_comilt_ss(gf(), _mm_setzero_ps()); }
int main(void)
{
    static __m128 (*const f[])(void) = { f0, f1, f2, f3, f4, f5, f6, f7, f8, f9, f10, f11, f12, f13, f14, f15, f16, f17, f18 };
    static __m128d (*const d[])(void) = { d0, d1, d2, d3, d4, d5, d6, d7, d8, d9, d10, d11, d12, d13 };
    static __m128i (*const i[])(void) = { i0, i1, i2, i3 };
    int n;
    vf[0] = _mm_setr_ps(2.25f, -3, 4, 5.5f), vf[1] = _mm_setr_ps(-1, 7, -8, 9);
    vd[0] = _mm_setr_pd(6.25, -3), vd[1] = _mm_setr_pd(-1, 7);
    vi[0] = _mm_setr_epi32(1, -2, 3, 0x40506070), vi[1] = _mm_setr_epi32(-1, 5, -6, 7);
    for (at = 0; at < 2; at++) {
        for (n = 0; n < (int)(sizeof f / sizeof *f); n++) {
            if (at && n == 9)
                continue;       /* (the root of -1: a NaN) */
            printf("f%d", n), take(f[n]()), printf("\n");
        }
        for (n = 0; n < (int)(sizeof d / sizeof *d); n++) {
            if (at && n == 6)
                continue;
            printf("d%d", n), take(_mm_castpd_ps(d[n]())), printf("\n");
        }
        for (n = 0; n < (int)(sizeof i / sizeof *i); n++)
            printf("i%d", n), take(_mm_castsi128_ps(i[n]())), printf("\n");
        pass(), passor(), passss();
        printf("\nboth"), take(both(vf[at], vf[!at])), take(four(vf[at], 3)), given(vf[at], vf[!at]);
        printf("\n%g %g %g %g %g", least(at * 5 - 3), most(at * 5 - 3), andnot(at * 5 - 3), wider(at * 5 - 3), narrower(at * 5 - 3));
        printf("\ntwo"), two(), sums(5);
        printf(" %d\n", compare());
    }
    printf("%d calls\n", calls);
    return 0;
}
