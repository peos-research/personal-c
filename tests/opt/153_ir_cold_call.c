/* Vectors and masks live across a call in a block that seldom runs keep
   their registers at x86-64-v4, saved around that call (x86_64-ir.c,
   scall): slow() writes zmm and mask registers. The hash is gcc's; where
   the CPU has no AVX-512 nothing is run */
#define HASH 0x3f5708e7u
#if defined(__GNUC__) && !defined(__PECC__) && !defined(__TINYC__)
#define NI __attribute__((noipa, target("arch=x86-64-v4")))
#else
#define NI __attribute__((noinline, target("arch=x86-64-v4")))
#endif
#include <stdio.h>
#include <string.h>
typedef int I __attribute__((vector_size(64))); typedef double D __attribute__((vector_size(64))); typedef int Y __attribute__((vector_size(32)));
typedef long long L __attribute__((vector_size(64)));
#define V4 target("arch=x86-64-v4")
#define N __attribute__((noinline, V4))
static int calls;
NI void slow(int i) { calls += i; __asm__ volatile("vpternlogd $0xff,%%zmm0,%%zmm0,%%zmm0\n vmovdqa64 %%zmm0,%%zmm1\n vmovdqa64 %%zmm0,%%zmm2\n vmovdqa64 %%zmm0,%%zmm3\n vmovdqa64 %%zmm0,%%zmm4\n vmovdqa64 %%zmm0,%%zmm5\n vmovdqa64 %%zmm0,%%zmm6\n vmovdqa64 %%zmm0,%%zmm7\n vmovdqa64 %%zmm0,%%zmm8\n vmovdqa64 %%zmm0,%%zmm9\n vmovdqa64 %%zmm0,%%zmm16\n vmovdqa64 %%zmm0,%%zmm17\n kxnorq %%k1,%%k1,%%k1\n kmovq %%k1,%%k2\n kmovq %%k1,%%k3\n kmovq %%k1,%%k4\n kmovq %%k1,%%k5\n kmovq %%k1,%%k6\n kmovq %%k1,%%k7\n vzeroupper" ::: "xmm0","xmm1","xmm2","xmm3","xmm4","xmm5","xmm6","xmm7","xmm8","xmm9","memory"); }
N I f1(I a, I b, const I *p, int n) { I s = a, t = b; for (int i = 0; i < n; i++) { if (__builtin_expect(p[i][0] == 77, 0)) slow(i); s += p[i] * b; t ^= s + a; } return s ^ t; }
N I f3(I a, I b, const I *p, int n) { unsigned short m = __builtin_ia32_cmpd512_mask(a, b, 1, -1); I s = a, t = b; for (int i = 0; i < n; i++) { if (__builtin_expect(p[i][0] == 77, 0)) slow(i); s = __builtin_ia32_paddd512_mask(s, p[i], s, m); t ^= s; } return s ^ t; }
N unsigned long long f4(L a, L b, const I *p, int n) { typedef char C __attribute__((vector_size(64))); unsigned long long m = __builtin_ia32_ucmpb512_mask((C)a, (C)b, 1, -1ull), q = 0; for (int i = 0; i < n; i++) { if (__builtin_expect(p[i][0] == 77, 0)) slow(i); q += __builtin_ia32_ucmpb512_mask((C)p[i], (C)a, 2, m); } return q; }
N Y f5(Y a, Y b, const I *p, int n) { Y s = a; for (int i = 0; i < n; i++) { if (__builtin_expect(p[i][0] == 77, 0)) slow(i), slow(1); s = s * b + a; } return s; }
N double f6(double x, double y, const I *p, int n) { double s = x; for (int i = 0; i < n; i++) { if (__builtin_expect(p[i][0] == 77, 0)) slow(i); s = s * y + x; } return s; }
static unsigned h;
N void run(void) { I p[8], a, b; int i, j; for (i = 0; i < 8; i++) for (j = 0; j < 16; j++) p[i][j] = (i * 16 + j) * 2654435761u; p[2][0] = p[5][0] = 77; for (j = 0; j < 16; j++) a[j] = j * 40503 - 200000, b[j] = 7 - j * 30011;
#define H(e) { __typeof__(e) r_ = e; unsigned w_[16] = {0}; memcpy(w_, &r_, sizeof r_); for (j = 0; j < 16; j++) h = h * 16777619 ^ w_[j]; }
H(f1(a, b, p, 8)) H(f3(a, b, p, 8)) H(f4((L)a, (L)b, p, 8)) H(f5(*(Y *)&a, *(Y *)&b, p, 8)) H(f6(1.25, .5, p, 8)) h = h * 16777619 ^ calls; }
int main(void)
{
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512dq")) {
        run();
        if (h != HASH)
            printf("%#x\n", h);
    }
    puts("ok");
    return 0;
}
