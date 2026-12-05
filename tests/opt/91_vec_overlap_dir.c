/* Vector loops over arrays that overlap (OPTI_VECTOR's run-time check
   before its vector loop, and the IR's, IR.7): a store and its loads in
   one buffer at element distances 0, 1, 2, 31, 32, 33, 64 and more, below
   and above, for 1, 2, 4 and 8-byte elements, each with every count up to
   a few vectors: a copy (memmove's forward loop, the store below the
   load: vectors may run), a sum of two loads, an op= store, two
   statements where a load comes after the other's store (its rounds as
   the scalar loop's: the symmetric check), loops walking pointers and
   counting down (the IR's rewriting, xv_ivcanon). Every result is
   compared with the same loop through volatile pointers, element by
   element, the guard bytes around it too, and hashed. The expected
   output is gcc's. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NB 8192
#define GUARD 64
static unsigned char buf[NB + 2 * GUARD], ref[NB + 2 * GUARD], pat[NB + 2 * GUARD + 256];
static uint32_t hash;
static int bad;

static void fill(unsigned k)
{
    memcpy(buf, pat + k % 256, sizeof buf);
    memcpy(ref, pat + k % 256, sizeof ref);
}

/* the whole buffer the same as the reference's; bytes [lo, hi) hashed */
static void compare_at(const char *what, int es, int dist, int n, int lo, int hi)
{
    if (lo < 0)
        lo = 0;
    if (hi > NB + 2 * GUARD)
        hi = NB + 2 * GUARD;
    for (int i = lo; i < hi; i++)
        hash = (hash ^ buf[i]) * 16777619u;
    if (memcmp(buf, ref, sizeof buf)) {
        if (bad++ < 20)
            printf("bad %s es %d dist %d n %d\n", what, es, dist, n);
    }
}

static int at_lo, at_hi;
#define compare(w, es, dist, n) compare_at(w, es, dist, n, at_lo, at_hi)

#define FNS(T)                                                                                     \
    __attribute__((noinline)) static void cp_##T(T *d, const T *s, int n)                          \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = s[i];                                                                           \
    }                                                                                              \
    __attribute__((noinline)) static void cpl_##T(T *d, const T *s, long n)                        \
    {                                                                                              \
        for (long i = 0; i < n; i++)                                                               \
            d[i] = s[i];                                                                           \
    }                                                                                              \
    __attribute__((noinline)) static void add_##T(T *d, const T *s, const T *t, int n)             \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = s[i] + t[i];                                                                    \
    }                                                                                              \
    __attribute__((noinline)) static void acc_##T(T *d, const T *s, int n)                         \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] += s[i];                                                                          \
    }                                                                                              \
    __attribute__((noinline)) static void two_##T(T *d, T *e, const T *s, int n)                   \
    {                                                                                              \
        for (int i = 0; i < n; i++) {                                                              \
            d[i] = s[i];                                                                           \
            e[i] = s[i] + 1;                                                                       \
        }                                                                                          \
    }                                                                                              \
    __attribute__((noinline)) static void late_##T(T *d, const T *s, const T *t, int n)            \
    {                                                                                              \
        for (int i = 0; i < n; i++) {                                                              \
            d[i] = s[i];                                                                           \
            d[i] += t[i];                                                                          \
        }                                                                                          \
    }                                                                                              \
    __attribute__((noinline)) static void walk_##T(T *d, const T *s, int n)                        \
    {                                                                                              \
        T *e = d + n;                                                                              \
        while (d < e)                                                                              \
            *d++ = *s++;                                                                           \
    }                                                                                              \
    __attribute__((noinline)) static void down_##T(T *d, const T *s, int n)                        \
    {                                                                                              \
        while (n--)                                                                                \
            d[n] = s[n];                                                                           \
    }                                                                                              \
    static void r_cp_##T(volatile T *d, volatile T *s, int n)                                      \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = s[i];                                                                           \
    }                                                                                              \
    static void r_add_##T(volatile T *d, volatile T *s, volatile T *t, int n)                      \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] = s[i] + t[i];                                                                    \
    }                                                                                              \
    static void r_acc_##T(volatile T *d, volatile T *s, int n)                                     \
    {                                                                                              \
        for (int i = 0; i < n; i++)                                                                \
            d[i] += s[i];                                                                          \
    }                                                                                              \
    static void r_two_##T(volatile T *d, volatile T *e, volatile T *s, int n)                      \
    {                                                                                              \
        for (int i = 0; i < n; i++) {                                                              \
            d[i] = s[i];                                                                           \
            e[i] = s[i] + 1;                                                                       \
        }                                                                                          \
    }                                                                                              \
    static void r_late_##T(volatile T *d, volatile T *s, volatile T *t, int n)                     \
    {                                                                                              \
        for (int i = 0; i < n; i++) {                                                              \
            d[i] = s[i];                                                                           \
            d[i] += t[i];                                                                          \
        }                                                                                          \
    }                                                                                              \
    static void r_down_##T(volatile T *d, volatile T *s, int n)                                    \
    {                                                                                              \
        while (n--)                                                                                \
            d[n] = s[n];                                                                           \
    }                                                                                              \
    static void run_##T(void)                                                                      \
    {                                                                                              \
        static const int dists[] = { 0, 1, 2, 3, 7, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100 };   \
        static const int counts[] = { 0, 1, 2, 7, 15, 16, 17, 31, 32, 33, 63, 64, 65, 97, 130 };  \
        const int es = (int)sizeof(T);                                                             \
        for (unsigned di = 0; di < sizeof dists / sizeof *dists; di++)                             \
            for (int sg = -1; sg <= 1; sg += 2) {                                                  \
                int dist = sg * dists[di];                                                         \
                for (unsigned ci = 0; ci < sizeof counts / sizeof *counts; ci++) {                 \
                    int n = counts[ci];                                                            \
                    int lo = GUARD + NB / 2, k;                                                       \
                    T *bd = (T *)(buf + lo), *bs = bd + dist, *bt = bd - 2 * dist + 3;             \
                    T *rd = (T *)(ref + lo), *rs = rd + dist, *rt = rd - 2 * dist + 3;             \
                    if (lo + (n + 2 * 100 + 4) * es > NB + GUARD || lo - (2 * 100 + 4) * es < GUARD) \
                        continue;                                                                  \
                    k = di * 1000 + ci * 7 + (sg > 0);                                             \
                    at_lo = lo - (2 * dists[di] + 8) * es, at_hi = lo + (n + 2 * dists[di] + 8) * es;                                             \
                    fill(k), cp_##T(bd, bs, n), r_cp_##T(rd, rs, n), compare("cp", es, dist, n);   \
                    fill(k), cpl_##T(bd, bs, n), r_cp_##T(rd, rs, n), compare("cpl", es, dist, n); \
                    fill(k), add_##T(bd, bs, bt, n), r_add_##T(rd, rs, rt, n);                     \
                    compare("add", es, dist, n);                                                   \
                    fill(k), add_##T(bd, bs, bs + 1, n), r_add_##T(rd, rs, rs + 1, n);             \
                    compare("add1", es, dist, n);                                                  \
                    fill(k), acc_##T(bd, bs, n), r_acc_##T(rd, rs, n), compare("acc", es, dist, n); \
                    fill(k), two_##T(bd, bd + 2 * dist, bs, n), r_two_##T(rd, rd + 2 * dist, rs, n); \
                    compare("two", es, dist, n);                                                   \
                    fill(k), two_##T(bs, bd, bd + 1, n), r_two_##T(rs, rd, rd + 1, n);             \
                    compare("two1", es, dist, n);                                                  \
                    fill(k), late_##T(bd, bt, bs, n), r_late_##T(rd, rt, rs, n);                   \
                    compare("late", es, dist, n);                                                  \
                    fill(k), walk_##T(bd, bs, n), r_cp_##T(rd, rs, n), compare("walk", es, dist, n); \
                    fill(k), down_##T(bd, bs, n), r_down_##T(rd, rs, n);                           \
                    compare("down", es, dist, n);                                                  \
                }                                                                                  \
            }                                                                                      \
        printf("%d-byte elements %08x\n", es, (unsigned)hash);                                     \
    }

FNS(uint8_t)
FNS(uint16_t)
FNS(uint32_t)
FNS(uint64_t)

/* float: a sum of two loads at a distance, the copy */
__attribute__((noinline)) static void fadd(float *d, const float *s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i] * 2.0f + 1.0f;
}

static void r_fadd(volatile float *d, volatile float *s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i] * 2.0f + 1.0f;
}

/* memmove as peccbench's mem.c has it */
__attribute__((noinline)) static void *k_memmove(void *d, const void *s, size_t n)
{
    unsigned char *dp = d;
    const unsigned char *sp = s;
    if (dp <= sp || dp >= sp + n) {
        for (size_t i = 0; i < n; i++)
            dp[i] = sp[i];
        return d;
    }
    while (n--)
        dp[n] = sp[n];
    return d;
}

int main(void)
{
    unsigned seed = 1;
    for (unsigned i = 0; i < sizeof pat; i++) {
        seed = seed * 1103515245u + 12345u;
        pat[i] = (unsigned char)(seed >> 16);
    }
    run_uint8_t();
    run_uint16_t();
    run_uint32_t();
    run_uint64_t();
    for (int dist = -40; dist <= 40; dist++)
        for (int n = 0; n < 80; n += 3) {
            at_lo = GUARD + 400 - 200, at_hi = GUARD + 400 + 500;
            float *bd = (float *)(buf + GUARD + 400), *rd = (float *)(ref + GUARD + 400);
            for (int i = 0; i < NB + 2 * GUARD; i += 4) {
                float x = (float)(i * 7 % 101) - 50.0f;
                memcpy(buf + i, &x, 4), memcpy(ref + i, &x, 4);
            }
            fadd(bd, bd + dist, n), r_fadd(rd, rd + dist, n), compare("fadd", 4, dist, n);
        }
    printf("float %08x\n", (unsigned)hash);
    for (int dist = -70; dist <= 70; dist++)
        for (int n = 0; n < 300; n += 13) {
            unsigned char *bd = buf + GUARD + 400, *rd = ref + GUARD + 400;
            at_lo = GUARD + 400 - 80, at_hi = GUARD + 400 + 380;
            fill(dist * 31 + n);
            k_memmove(bd, bd + dist, n);
            memmove(rd, rd + dist, n);
            compare("memmove", 1, dist, n);
        }
    printf("memmove %08x\n", (unsigned)hash);
    printf("bad %d\n", bad);
    return 0;
}
