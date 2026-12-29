/* Masks and masked operations made simpler in the IR (PECC-IR.md
   7, x86_64-irk.c): logic of masks in mask registers, kortest, vptestm,
   vpternlog, selects by a comparison (vpblendm, minima and maxima),
   masked moves with the operation before them, {1toN}, rotates, unsigned
   conversions. The hash is gcc's; where the CPU has no AVX-512 nothing is
   run */
#define HASH 0x3587faa8u
#include <stdio.h>
#include <string.h>
#define N __attribute__((noinline, target("arch=x86-64-v4")))
static unsigned H = 1;
static void mix(unsigned x) { H = H * 16777619 ^ x; }
typedef int I __attribute__((vector_size(64))); typedef unsigned U __attribute__((vector_size(64)));
typedef int I_u __attribute__((vector_size(64), aligned(1))); typedef char B_u __attribute__((vector_size(64), aligned(1)));
typedef float F __attribute__((vector_size(64))); typedef float F_u __attribute__((vector_size(64), aligned(4)));
typedef char B __attribute__((vector_size(64))); typedef long long L __attribute__((vector_size(64)));
typedef int Y __attribute__((vector_size(32)));
typedef unsigned short M; typedef unsigned long long M64;
#define lt(a,b) __builtin_ia32_cmpd512_mask(a,b,1,(M)-1)
#define ltm(a,b,m) __builtin_ia32_cmpd512_mask(a,b,1,m)
#define eq(a,b) __builtin_ia32_cmpd512_mask(a,b,0,(M)-1)
#define ne(a,b) __builtin_ia32_cmpd512_mask(a,b,4,(M)-1)
#define add(a,b,c,m) __builtin_ia32_paddd512_mask(a,b,c,m)
#define Z ((I){0})
N int k1_and(I *p, int n) { int c = 0; for (int i = 0; i < n; i++) { M m = lt(p[i], p[i + 1]) & lt(p[i + 1], p[i + 2]); if (m) c++; } return c; }
N int k2_strlen(const char *s) { const char *p = s; for (;; p += 64) { M64 m = __builtin_ia32_ucmpb512_mask(*(B_u *)p, (B){0}, 0, ~0ull); if (m) return p - s + __builtin_ctzll(m); } }
N int k3_filter(int *d, const int *s, int n, int t) { int k = 0; I v = __builtin_ia32_pbroadcastd512_gpr_mask(t, Z, (M)-1); for (int i = 0; i < n; i += 16) { I x = *(I_u *)(s + i); M m = lt(v, x); __builtin_ia32_compressstoresi512_mask((void *)(d + k), x, m); k += __builtin_popcount(m); } return k; }
N I k4_blend(I a, I b, I c) { M m = lt(a, b); a = add(a, c, a, m); return __builtin_ia32_blendmd_512_mask(a, c, lt(a, c)); }
N I k5_tern(I a, I b, I c) { return (a & b) | (c & ~a); }
N I k5_maj(I a, I b, I c) { return ((a & b) ^ (a & c) ^ (b & c)) + (a ^ b ^ c); }
N I k6_sel(I a, I b) { I m = a > b; return (a & m) | (b & ~m); }
N I k6_and(I a, I b, I c) { return (a > b) & c; }
N void k7_tail(int *d, const int *a, const int *b, int n) { int i; M m; for (i = 0; i < n; i += 16) { m = n - i >= 16 ? 0xffff : (1u << (n - i)) - 1; __builtin_ia32_storedqusi512_mask((void *)(d + i), __builtin_ia32_loaddqusi512_mask((void *)(a + i), Z, m) + __builtin_ia32_loaddqusi512_mask((void *)(b + i), Z, m), m); } }
N I k8_bc(I a, const int *p) { return a + __builtin_ia32_pbroadcastd512_gpr_mask(p[3], Z, (M)-1); }
N F k8_bcf(F a, const float *p) { return a * (F){p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1],p[1]}; }
N int k9_test(I *p, int n) { int c = 0; for (int i = 0; i < n; i++) if (ne(p[i], Z)) c += 3; return c; }
N int k9_testand(I *p, I q, int n) { int c = 0; for (int i = 0; i < n; i++) c += __builtin_popcount(eq(p[i] & q, Z)); return c; }
N int k10_all(I a, I b) { return eq(a, b) == 0xffff; }
N int k10_or(I a, I b, I c) { if ((M)(eq(a, b) | eq(a, c)) == 0xffff) return 5; return 7; }
N double k11_ud(unsigned long long x) { return (double)x * 0.5; }
N unsigned long long k11_du(double x) { return (unsigned long long)x + 1; }
N double k11_u32(unsigned x) { return x + 0.25; }
N unsigned k11_du32(float x) { return (unsigned)x; }
N void k12_min(I *d, I *a, int n) { for (int i = 0; i < n; i++) d[i] = __builtin_ia32_paddd512_mask(a[i], d[i], a[i], lt(a[i], d[i])) ; }
N F k13_fma(F *p, F a, F b, int n) { for (int i = 0; i < n; i++) a = __builtin_ia32_vfmaddps512_mask(a, p[i], b, (M)-1, 4); return a; }
N I k14_ones(I a) { return ~a; }
N I k14_neg(I a, I b) { return a + ~(a ^ b); }
N I k15_masks(I a, I b, I c, I d) { M m = lt(a, b), q = lt(c, d); return add(a, b, c, (M)(m & ~q)) ^ add(c, d, a, (M)(m ^ q)) ^ add(c, a, d, (M)~m); }
N I k16_masked3(I a, I b, int m) { return add(a, b, add(b, a, a, (M)m), (M)(m >> 8)); }
N Y k17_y(Y a, Y b, Y c) { return (a ^ b) & c; }
N int k18_memeq(const char *a, const char *b, int n) { for (int i = 0; i < n; i += 64) if (__builtin_ia32_ucmpb512_mask(*(B_u *)(a + i), *(B_u *)(b + i), 4, ~0ull)) return 0; return 1; }

typedef unsigned UU __attribute__((vector_size(64))); typedef unsigned long long LL __attribute__((vector_size(64))); typedef unsigned UY __attribute__((vector_size(32)));
N UU r1(UU x) { return x << 7 | x >> 25; }
N LL r2(LL x, LL y) { return (x >> 14 | x << 50) ^ (x >> 18 | x << 46) ^ (y >> 41 ^ y << 23); }
N UY r3(UY x, UY y) { return y ^ (x << 16 | x >> 16); }
N UU r4(UU x) { return x << 7 | x >> 24; }
N UU cha(UU a, UU b, UU c, UU d) { for (int i = 0; i < 10; i++) { a += b; d ^= a; d = d << 16 | d >> 16; c += d; b ^= c; b = b << 12 | b >> 20; a += b; d ^= a; d = d << 8 | d >> 24; c += d; b ^= c; b = b << 7 | b >> 25; } return a ^ b ^ c ^ d; }
N void kmain(void)
{
    static _Alignas(64) int a[256], b[256], d[300]; int i; I r; F f; unsigned h = 0; Y y;
    for (i = 0; i < 256; i++) a[i] = (i * 2654435761u) >> 3, b[i] = (i * 40503u) << 13;
    I *p = (I *)a, *q = (I *)b; F *g = (F *)a;
#define P(x) mix((unsigned)(x))
#define V(x) r = (I)(x), P(h = 0), h = 0; for (i = 0; i < 16; i++) h = h * 31 + r[i]; P(h)
    P(k1_and(p, 14)); char s[200]; memset(s, 1, 200); s[177] = 0; P(k2_strlen(s)); P(k3_filter(d, a, 256, 70000000)); for (i = 0; i < 256; i++) h = h * 31 + d[i]; P(h);
    V(k4_blend(p[0], q[1], p[2])); V(k5_tern(p[0], q[1], p[2])); V(k5_maj(p[0], q[1], p[2])); V(k6_sel(p[0], q[1])); V(k6_and(p[0], q[1], q[2]));
    k7_tail(d, a, b, 205); V(*(I_u *)(d + 192)); V(k8_bc(p[1], b)); V(k8_bcf(g[1], (float *)a + 7)); P(k9_test(q, 16)); P(k9_testand(p, q[3], 16)); P(k10_all(p[0], p[0])); P(k10_all(p[0], p[1])); P(k10_or(p[0], p[0], p[1]));
    { double q_[5] = { k11_ud(~0ull), k11_du(1.5e19), k11_du(7.9), k11_u32(4000000000u), k11_du32(3e9f) }; for (i = 0; i < 10; i++) P(((unsigned *)q_)[i]); } k12_min((I *)d, p, 14); V(((I *)d)[3]); V(k13_fma(g, g[1], g[2], 1));
    V(k14_ones(p[0])); V(k14_neg(p[0], q[0])); V(k15_masks(p[0], q[1], p[2], q[3])); V(k16_masked3(p[0], q[0], 0x5a3c71)); y = k17_y(*(Y *)a, *(Y *)b, *(Y *)(a + 8)); for (i = 0; i < 8; i++) P(y[i]); P(k18_memeq(s, s, 128)); P(k18_memeq(s, s + 1, 190));
    }
#undef V
N void rmain(void)
{
    UU x; LL y, z; UY w; unsigned i, h = 0; for (i = 0; i < 16; i++) x[i] = i * 2654435761u; for (i = 0; i < 8; i++) y[i] = i * 0x9e3779b97f4a7c15ull + 5, z[i] = ~y[i] * 3, w[i] = x[i + 3];
#define V(e, n, t) { t r = e; for (i = 0; i < n; i++) h = h * 31 + (unsigned)(r[i] ^ (unsigned long long)r[i] >> 32); mix(h); }
V(r1(x), 16, UU) V(r2(y, z), 8, LL) V(r3(w, w + 1), 8, UY) V(r4(x), 16, UU) V(cha(x, x + 1, x * 3, x ^ 9), 16, UU) }
int main(void)
{
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512dq")) {
        kmain(), rmain();
        if (H != HASH)
            printf("%#x\n", H);
    }
    puts("ok");
    return 0;
}
