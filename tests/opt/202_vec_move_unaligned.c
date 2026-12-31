/* A 16- or 32-byte vector read from any address and widened with zeros: the
   move of its register took the load as its operand and stayed vmovdqa, which
   faults at an address that is not a multiple of the vector's size. (Seen
   with -fno-opt-irsel; the default sets had the move gone before.) */
#include <stdio.h>
#include <string.h>

typedef long long d16 __attribute__((vector_size(16)));
typedef long long d32 __attribute__((vector_size(32)));
typedef long long d32_ __attribute__((vector_size(32), aligned(1), may_alias));
typedef long long d16_ __attribute__((vector_size(16), aligned(1), may_alias));

static _Alignas(64) unsigned char from[256], to[64];

__attribute__((noinline, target("avx"))) void widen(const unsigned char *p, unsigned char *q)
{
    *(d32_ *)q = (d32)__builtin_ia32_pecc_zext256(*(const d16_ *)(p + 17));
}

__attribute__((noinline, target("avx512f"))) void widen64(const unsigned char *p, unsigned char *q)
{
    typedef long long d64_ __attribute__((vector_size(64), aligned(1), may_alias));
    *(d64_ *)q = (d64_)__builtin_ia32_pecc_zext256_512(*(const d32_ *)(p + 48));
}

int main(void)
{
    int bad = 0;
    for (int i = 0; i < 256; i++)
        from[i] = (unsigned char)(i * 7 + 1);
    memset(to, 90, 64);
    widen(from, to);
    for (int i = 0; i < 64; i++)
        bad += to[i] != (i < 16 ? from[17 + i] : i < 32 ? 0 : 90);
    if (__builtin_cpu_supports("avx512f")) {
        widen64(from, to);
        for (int i = 0; i < 64; i++)
            bad += to[i] != (i < 32 ? from[48 + i] : 0);
    }
    printf("%d wrong\n", bad);
    return 0;
}
