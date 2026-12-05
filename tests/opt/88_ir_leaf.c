/* Leaves without a frame (-fopt-irleaf): functions that call nothing
   and need no stack lose push %rbp, mov %rsp, %rbp and leave; those
   that need one keep it: a local array, a parameter passed on the stack,
   the frame's address, a variable-length array, a spill under pressure,
   a callee-saved register, a vector loop, the stack protector's canary.
   Several returns, a loop, floating and vector code, rep movs, a switch,
   and leaves called from a caller with its frame and from one another's
   caller in a recursion. The expected output is gcc's. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <immintrin.h>

typedef uint64_t u64;

__attribute__((noinline)) static u64 mul3(u64 x) { return x * 3; }
__attribute__((noinline)) static int sign(long x)
{
    if (x < 0)
        return -1;
    if (x > 0)
        return 1;
    return 0;
}
__attribute__((noinline)) static u64 sum(const u64 *p, int n)
{
    u64 s = 0;
    for (int i = 0; i < n; i++)
        s += p[i] ^ (s >> 3);
    return s;
}
__attribute__((noinline)) static double poly(double x) { return ((x * 0.5 + 1.25) * x - 3.0) * x + 0.125; }
__attribute__((noinline)) static void copy(void *d, const void *s, size_t n) { __builtin_memcpy(d, s, n); }
__attribute__((noinline)) static int classify(int c)
{
    switch (c) {
    case 0: return 11;
    case 1: return 22;
    case 2: return 35;
    case 3: return 47;
    case 4: return 51;
    case 5: return 68;
    case 6: return 70;
    case 7: return 89;
    default: return -c;
    }
}
__attribute__((noinline)) static u64 vsum(const uint32_t *p)
{
    __m256i a = _mm256_loadu_si256((const __m256i *)p), b = _mm256_loadu_si256((const __m256i *)(p + 8));
    __m256i s = _mm256_add_epi32(_mm256_mullo_epi32(a, b), _mm256_xor_si256(a, _mm256_srli_epi32(b, 3)));
    return (u64)_mm256_extract_epi64(s, 0) + (u64)_mm256_extract_epi64(s, 1) * 3
        + (u64)_mm256_extract_epi64(s, 2) * 5 + (u64)_mm256_extract_epi64(s, 3) * 7;
}
/* (frames kept) */
__attribute__((noinline)) static int arr(int k)
{
    volatile int a[8];
    for (int i = 0; i < 8; i++)
        a[i] = i * k;
    return a[k & 7] + a[(k + 3) & 7];
}
__attribute__((noinline)) static long stackargs(long a, long b, long c, long d, long e, long f, long g, long h)
{
    return a - b + c - d + e - f + g * 3 - h * 5;
}
__attribute__((noinline)) static uintptr_t frameaddr(void) { return (uintptr_t)__builtin_frame_address(0) & 15; }
__attribute__((noinline)) static int vla(int n)
{
    volatile char b[n + 1];
    for (int i = 0; i <= n; i++)
        b[i] = (char)i;
    return b[n / 2] + n;
}
__attribute__((noinline)) static u64 pressure(const u64 *p)
{
    u64 a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], g = p[6], h = p[7], i = p[8];
    u64 j = p[9], k = p[10], l = p[11], m = p[12], n = p[13], o = p[14], q = p[15], r = p[16], s = p[17];
    for (int t = 0; t < 5; t++) {
        a += b * c; b ^= c + d; c += d * e; d ^= e + f; e += f * g; f ^= g + h; g += h * i; h ^= i + j;
        i += j * k; j ^= k + l; k += l * m; l ^= m + n; m += n * o; n ^= o + q; o += q * r; q ^= r + s;
        r += s * a; s ^= a + b;
    }
    return a + b + c + d + e + f + g + h + i + j + k + l + m + n + o + q + r + s;
}
__attribute__((noinline)) static void vloop(int *d, const int *s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i] * 3 + 1;
}
__attribute__((noinline)) static int canary(int k)
{
    char buf[32];
    for (int i = 0; i < 32; i++)
        buf[i] = (char)(i + k);
    return buf[k & 31] * 2;
}

/* a caller with a frame, recursing, calling the leaves */
__attribute__((noinline)) static u64 deep(int n, const u64 *p)
{
    if (n == 0)
        return mul3(p[0]) + (u64)sign((long)p[1] - 5);
    return deep(n - 1, p + 1) * 7 + mul3((u64)n) + (u64)classify(n);
}

int main(void)
{
    u64 v[32];
    uint32_t w[16];
    int d[40], s[40], i;
    char dst[40], src[40];
    for (i = 0; i < 32; i++)
        v[i] = (u64)i * 0x9e3779b97f4a7c15ull;
    for (i = 0; i < 16; i++)
        w[i] = (uint32_t)(i * 2654435761u);
    for (i = 0; i < 40; i++)
        s[i] = i * i - 7, src[i] = (char)('a' + i % 26);
    printf("mul3 %llu sign %d %d %d\n", (unsigned long long)mul3(14), sign(-9), sign(0), sign(4));
    printf("sum %llx\n", (unsigned long long)sum(v, 32));
    printf("poly %.17g %.17g\n", poly(1.5), poly(-2.25));
    copy(dst, src, 40);
    printf("copy %.40s\n", dst);
    for (i = -1; i < 10; i++)
        printf("classify %d %d\n", i, classify(i));
    printf("vsum %llx\n", (unsigned long long)vsum(w));
    printf("arr %d stackargs %ld frameaddr %lu vla %d\n", arr(5), stackargs(1, 2, 3, 4, 5, 6, 7, 8),
           (unsigned long)frameaddr(), vla(9));
    printf("pressure %llx\n", (unsigned long long)pressure(v));
    vloop(d, s, 40);
    printf("vloop %d %d %d\n", d[0], d[17], d[39]);
    printf("canary %d\n", canary(7));
    printf("deep %llx\n", (unsigned long long)deep(12, v));
    return 0;
}
