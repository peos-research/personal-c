/* __builtin_shufflevector of constant indexes, the ones each one
   instruction: a blend of two vectors' elements in their places
   (vpblendd at AVX2, pblendw at SSE4.1), one 256-bit vector's 8-byte
   elements (vpermq, vpermpd), 4-byte ones within their halves (vpshufd)
   or across them (vpermd, vpermps by a constant). -1 any element. The
   expected output is gcc's (-1's elements not printed). */
#include <stdio.h>

typedef int v8i __attribute__((vector_size(32)));
typedef int v4i __attribute__((vector_size(16)));
typedef float v8f __attribute__((vector_size(32)));
typedef float v4f __attribute__((vector_size(16)));
typedef long v4l __attribute__((vector_size(32)));
typedef double v4d __attribute__((vector_size(32)));
typedef short v8s __attribute__((vector_size(16)));
typedef long v2l __attribute__((vector_size(16)));

#define NI __attribute__((noinline)) static

NI v4i blend4(v4i a, v4i b) { return __builtin_shufflevector(a, b, 0, 5, 2, 7); }
NI v4f blendf(v4f a, v4f b) { return __builtin_shufflevector(a, b, 4, 1, 6, 3); }
NI v8s blendw(v8s a, v8s b) { return __builtin_shufflevector(a, b, 8, 1, 10, 3, 4, 13, 6, 15); }
NI v2l blendq(v2l a, v2l b) { return __builtin_shufflevector(a, b, 2, 1); }
NI v8i blend8(v8i a, v8i b) { return __builtin_shufflevector(a, b, 0, 9, 10, 3, 12, 5, 6, 15); }
NI v8i rev8(v8i a) { return __builtin_shufflevector(a, a, 7, 6, 5, 4, 3, 2, 1, 0); }
NI v8f rev8f(v8f a) { return __builtin_shufflevector(a, a, 7, 6, 5, 4, 3, 2, 1, 0); }
NI v8i lane8(v8i a) { return __builtin_shufflevector(a, a, 1, 0, 3, 2, 5, 4, 7, 6); }
NI v8i lanex(v8i a) { return __builtin_shufflevector(a, a, 3, -1, 1, 0, 7, 6, -1, 4); }
NI v4l perm4(v4l a) { return __builtin_shufflevector(a, a, 3, 1, 2, 0); }
NI v4d perm4d(v4d a) { return __builtin_shufflevector(a, a, 2, 3, 0, 1); }
NI v8i bsrc(v8i a, v8i b) { return __builtin_shufflevector(a, b, 15, 14, 13, 12, 11, 10, 9, 8); }

#define P(v, n) do { for (int i_ = 0; i_ < (n); i_++) printf("%g ", (double)(v)[i_]); printf("\n"); } while (0)

int main(void)
{
    v4i a = { 1, 2, 3, 4 }, b = { 5, 6, 7, 8 };
    v4f fa = { 1.5f, 2.5f, 3.5f, 4.5f }, fb = { -1, -2, -3, -4 };
    v8s sa = { 1, 2, 3, 4, 5, 6, 7, 8 }, sb = { -1, -2, -3, -4, -5, -6, -7, -8 };
    v2l la = { 1L << 40, 2 }, lb = { -3, -(1L << 41) };
    v8i x = { 10, 11, 12, 13, 14, 15, 16, 17 }, y = { 20, 21, 22, 23, 24, 25, 26, 27 };
    v8f fx = { 0.5f, 1, 2, 3, 4, 5, 6, 7.5f };
    v4l q = { 100, 200, 300, -400 };
    v4d d = { 0.25, 0.5, 1, 2 };
    v8i lx = lanex(x);
    P(blend4(a, b), 4);
    P(blendf(fa, fb), 4);
    P(blendw(sa, sb), 8);
    P(blendq(la, lb), 2);
    P(blend8(x, y), 8);
    P(rev8(x), 8);
    P(rev8f(fx), 8);
    P(lane8(x), 8);
    printf("%d %d %d %d %d %d\n", lx[0], lx[2], lx[3], lx[4], lx[5], lx[7]);
    P(perm4(q), 4);
    P(perm4d(d), 4);
    P(bsrc(x, y), 8);
    return 0;
}
