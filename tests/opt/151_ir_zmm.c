/* AVX-512 in the IR (PECC-IR.md 4): zmm values and masks, more
   alive than the registers hold (40 vectors, 12 masks), calls in between,
   merging into an operand, a vector used after it was merged into, gathers
   and scatters (whose mask register is cleared) with the mask used again,
   masked loads and stores, roundings, zmm arguments and results. The hash
   is gcc's; where the CPU has no AVX-512 nothing is run */
#define HASH 0xd4c892fbu
#include <stdio.h>
#include <string.h>

typedef int I __attribute__((vector_size(64)));
typedef long long L __attribute__((vector_size(64)));
typedef float F __attribute__((vector_size(64)));
typedef char B __attribute__((vector_size(64)));
typedef int I256 __attribute__((vector_size(32)));
typedef int I128 __attribute__((vector_size(16)));
typedef char B128 __attribute__((vector_size(16)));
typedef unsigned short M;
typedef unsigned long long M64;
#define V4 __attribute__((noinline, target("arch=x86-64-v4")))
#define add(a, b, c, m) __builtin_ia32_paddd512_mask(a, b, c, m)
#define tern(a, b, c, i, m) __builtin_ia32_pternlogd512_mask(a, b, c, i, m)
#define lt(a, b, m) __builtin_ia32_cmpd512_mask(a, b, 1, m)
#define NONE ((I){0})
#define ALL ((M)-1)

static unsigned h = 1;
static _Alignas(64) unsigned mem[256];
static void mix(const void *p, int n)
{
    const unsigned char *c = p;
    while (n--)
        h = h * 31 + *c++;
}
__attribute__((noinline)) static int call(int x) { return x * 7 + 1; }

#define N10(X, d) X(d##0) X(d##1) X(d##2) X(d##3) X(d##4) X(d##5) X(d##6) X(d##7) X(d##8) X(d##9)
#define N40(X) N10(X, ) N10(X, 1) N10(X, 2) N10(X, 3)
#define DECL(i) I v##i = *(I *)(mem + (i##u * 5 & 15) * 16) + i;
#define SUM(i) s = (s ^ v##i) * 3 + v##i;
#define R(a, b, c) a = add(a, b, c, m1); c = tern(c, a, b, 0x96, m2); b = (a & ~c) + (b >> 3); m1 ^= lt(a, c, m2); \
    m2 = m2 + lt(b, c, ALL);

V4 static void vectors(int n)
{
    I s = NONE;
    M m1 = 0x5a3c, m2 = 0xc3f1;
    N40(DECL)
    for (int i = 0; i < n; i++) {
        R(v0, v1, v2) R(v3, v4, v5) R(v6, v7, v8) R(v9, v10, v11) R(v12, v13, v14) R(v15, v16, v17)
        R(v18, v19, v20) R(v21, v22, v23) R(v24, v25, v26) R(v27, v28, v29) R(v30, v31, v32) R(v33, v34, v35)
        R(v36, v37, v38) R(v39, v0, v1) R(v2, v17, v30)
        if (i == n / 2)
            v7 = __builtin_ia32_pbroadcastd512_gpr_mask(call(m1), v7, m2);
    }
    N40(SUM)
    mix(&s, 64), mix(&m1, 2), mix(&m2, 2);
}

V4 static void masks(int n)
{
    I a = *(I *)mem, b = *(I *)(mem + 16), c = *(I *)(mem + 32);
    M m0 = lt(a, b, ALL), m1 = lt(b, a, ALL), m2 = lt(a, c, ALL), m3 = lt(c, a, ALL), m4 = lt(b, c, ALL), m5 = lt(c, b, ALL);
    M m6 = m0 ^ m2, m7 = m1 & ~m4, m8 = ~m3, m9 = m5 | m0, m10 = m2 << 3, m11 = m4 >> 5;
    int k = 0;
    for (int i = 0; i < n; i++) {
        a = add(a, b, a, m0), b = add(b, c, NONE, m1), c = add(c, a, b, m2);
        a = tern(a, b, c, 0x1e, m3), b = tern(b, c, a, 0xe8, m4), c = tern(c, a, b, 0x69, m5);
        a = add(a, c, c, m6), b = add(a, b, a, m7), c = add(c, c, a, m8);
        a = add(a, b, b, m9), b = add(b, a, b, m10), c = add(b, c, b, m11);
        m0 = m1 & lt(a, b, ALL), m1 = m2 | m3, m2 = lt(b, c, m4), m3 = ~m0, m4 = m5 ^ m6, m5 = lt(a, c, m7);
        m6 = __builtin_ia32_ptestmd512(a, b, m8), m7 = m9 & ~m10, m8 = m11 + 3, m9 = __builtin_ia32_cvtd2mask512(c);
        m10 = __builtin_ia32_kunpckhi(m1, m2), m11 = __builtin_ia32_kxnorhi(m3, m4);
        if (m0 & m5)
            k += call(k);
        if ((M)(m1 | m2) == 0xffff)
            k ^= 5;
        if (!(m6 | m7))
            k += 3;
        k += __builtin_ia32_kortestchi(m8, m9) + __builtin_popcount(m10);
    }
    mix(&a, 64), mix(&b, 64), mix(&c, 64), mix(&k, 4);
}

V4 static void memory(int n)
{
    I a = *(I *)mem, x = *(I *)(mem + 64) & 255, s = NONE;
    for (int i = 0; i < n; i++) {
        M m = lt(a, x << 20, ALL);
        a = __builtin_ia32_gathersiv16si(a, mem, x, m, 4);
        s = add(s, a, a, m);                            /* (the gather's mask again) */
        x = __builtin_ia32_gathersiv16si(x, mem, x, ALL, 4) & 255;
        __builtin_ia32_scattersiv16si(mem, m, x, s, 4);
        s = add(s, a, x, m) + __builtin_ia32_expandsi512_mask(s, a, m);
        a = __builtin_ia32_loaddqusi512_mask((void *)(mem + 3 * i + 1), a, ~m);
        __builtin_ia32_compressstoresi512_mask((void *)(mem + 5 * i), s, m);
        __builtin_ia32_storedqusi512_mask((void *)(mem + 7 * i + 2), a, m >> 1);
        __builtin_ia32_pmovdb512mem_mask((void *)(mem + 9 * i), a, m);
        s += __builtin_ia32_expandloadsi512_mask((void *)(mem + i), x, m);
        s ^= (I)__builtin_ia32_loaddquqi512_mask((void *)((char *)mem + i), (B)s, (M64)m * 0x10001000100010ull);
    }
    mix(&a, 64), mix(&s, 64), mix(mem, sizeof mem);
}

V4 static F round4(F a, F b, F c, M m)
{
    a = __builtin_ia32_addps512_mask(a, b, c, m, 9) + __builtin_ia32_addps512_mask(a, b, a, m, 10);
    b = __builtin_ia32_vfmaddps512_mask(a, b, c, m, 11);
    c = __builtin_ia32_vfmaddps512_mask3(a, b, c, m, 4);
    return a * __builtin_ia32_vfmaddps512_maskz(b, c, a, m, 8) - c;
}
V4 static I nine(I a, I b, I c, I d, I e, I f, I g, I i, I j) { return a - b * 3 + (c ^ d) - (e & f) + g - (i | j); }
V4 static void calls(void)
{
    I a = *(I *)mem, b = a + 1, c = a * 5;
    F f = __builtin_convertvector(a >> 12, F), g = f * 0.37f;
    I128 q = __builtin_ia32_extracti32x4_mask(c, 2, (I128)(B128){0}, 5);
    for (int i = 0; i < 4; i++) {
        c = nine(a, b, c, a + b, b + c, a, a * b, b, c);
        b = nine(c, b, a, a, b, c, a, b, c + i);
        f = round4(g, f * 0.001f, f, 0x3c5a + i), g = round4(f * 0.002f, g, g * 0.5f, ~i);
    }
    mix(&b, 64), mix(&c, 64), mix(&f, 64), mix(&g, 64), mix(&q, 16);
}

int main(void)
{
    if (__builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512dq")) {
        for (int i = 0; i < 256; i++)
            mem[i] = (i * 2654435761u) ^ i << 7;
        vectors(9);
        calls();
        masks(50);
        memory(20);
    } else
        h = HASH;
    if (h != HASH)
        printf("%#x\n", h);
    puts("ok");
    return 0;
}
