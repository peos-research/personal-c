/* The IR's vector loops' last round of half the lanes (IR.7): after the
   rounds of 256 bits, one of 128 where half a vector or more is left,
   then the scalar loop: every count around each width (8 ints, 16 shorts,
   32 bytes, 8 floats), reductions (+ ^ | and & whose start is all ones in
   the high lanes that round does not touch, a count of comparisons, an
   or-reduction under #pragma omp simd), maps over their own loads at
   small distances (the places checked before either round), loads two
   structs' members (pairs), a byte swap, values stored as bytes from int
   lanes, the counter in lanes, and a loop the front made vector first
   (OPTI_VECTOR: its rounds left stay scalar). The expected output is
   gcc's. */
#include <stdint.h>
#include <stdio.h>

struct pt { int x, y; };

__attribute__((noinline)) static int isum(const int *a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
__attribute__((noinline)) static unsigned iand(const unsigned *a, int n) { unsigned s = ~0u; for (int i = 0; i < n; i++) s &= a[i] | 0x10; return s; }
__attribute__((noinline)) static unsigned ixor(const unsigned *a, const unsigned *b, int n) { unsigned s = 0; for (int i = 0; i < n; i++) s ^= a[i] * b[i]; return s; }
__attribute__((noinline)) static long cnt(const int *a, int k, int n) { long c = 0; for (int i = 0; i < n; i++) c += a[i] > k; return c; }
__attribute__((noinline)) static uint64_t ior(const uint32_t *a, int n)
{
    uint64_t s = 0;
#pragma omp simd reduction(|: s)
    for (int i = 0; i < n; i++)
        s |= a[i];
    return s;
}
__attribute__((noinline)) static void map(int *d, const int *a, int n) { for (int i = 0; i < n; i++) d[i] = (int)((unsigned)a[i] * 3u + (unsigned)i); }
__attribute__((noinline)) static void bmap(uint8_t *d, const uint8_t *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] > 10 ? a[i] - 10 : 0; }
__attribute__((noinline)) static void smap(int16_t *d, const int16_t *a, int n) { for (int i = 0; i < n; i++) d[i] = (int16_t)(a[i] + 5); }
__attribute__((noinline)) static void trunc8(uint8_t *d, const int *a, int n) { for (int i = 0; i < n; i++) d[i] = (uint8_t)(a[i] * 7 >> 2); }
__attribute__((noinline)) static int ptsum(const struct pt *p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i].x; return s; }
__attribute__((noinline)) static void bswap(uint32_t *d, const uint32_t *a, int n) { for (int i = 0; i < n; i++) { uint32_t x = a[i]; d[i] = x >> 24 | (x >> 8 & 0xff00) | (x << 8 & 0xff0000) | x << 24; } }
__attribute__((noinline)) static void fmap(float *d, const float *a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] + 2.0f; }

#define N 400
static int A[N], D[N];
static unsigned U[N], V[N];
static uint8_t B8[N], D8[N];
static int16_t S16[N], D16[N];
static struct pt P[N];
static float F[N], FD[N];
static uint64_t h;
static void mix(uint64_t x) { h = (h ^ x) * 0x100000001b3ULL; }

int main(void)
{
    for (int n = 0; n < 100; n++) {
        h = 0;
        for (int i = 0; i < N; i++) {
            A[i] = (i * 37 + n) % 101 - 50, D[i] = i;
            U[i] = ~(1u << (i % 31)) ^ (unsigned)n, V[i] = (unsigned)(i * 2654435761u);
            B8[i] = (uint8_t)(i * 7 + n), D8[i] = 0, S16[i] = (int16_t)(i * 300 - n), D16[i] = 0;
            P[i].x = i - n, P[i].y = -i;
            F[i] = (float)i * 0.5f, FD[i] = 0;
        }
        mix((uint64_t)isum(A, n));
        mix(iand(U, n));
        mix(ixor(U, V, n));
        mix((uint64_t)cnt(A, 3, n));
        mix(ior(V, n));
        mix((uint64_t)ptsum(P, n));
        map(D, A, n);
        bmap(D8, B8, n);
        smap(D16, S16, n);
        bswap(V + 3, V, n);
        fmap(FD, F, n);
        for (int i = 0; i < N; i++)
            mix((uint64_t)D[i] ^ (uint64_t)D8[i] << 32 ^ (uint64_t)(uint16_t)D16[i] << 40 ^ V[i] ^ (uint64_t)FD[i] << 20);
        trunc8(D8, A, n);
        /* over their own loads: 1, 2, 5 and 9 elements apart */
        map(A + 1, A, n), map(A, A + 2, n), bmap(B8 + 5, B8, n), smap(S16 + 9, S16, n), map(A + 9, A, n);
        for (int i = 0; i < N; i++)
            mix((uint64_t)A[i] ^ (uint64_t)B8[i] << 32 ^ (uint64_t)(uint16_t)S16[i] << 40 ^ (uint64_t)D8[i] << 56);
        printf("%d %016llx\n", n, (unsigned long long)h);
    }
    return 0;
}
