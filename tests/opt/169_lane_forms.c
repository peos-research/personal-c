/* Loops over lanes in the forms the other tests leave out (found with
   `build pecc-coverage`): negation, complement, rotations, byte swaps, counts
   of bits, shifts by a variable of narrow elements, conversions between lanes
   of different widths, arrays walked down, addresses of several terms,
   selections, reductions; and masks to vectors and back, minima made of a
   comparison and a blend, masks that are all ones. Each loop is compared with
   itself over a volatile counter, for every length to 70 and a long one. */
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#if defined __AVX512F__ && defined __AVX512VL__ && defined __AVX512DQ__ && defined __AVX512BW__
#include <immintrin.h>
#define MASKS 1
#endif

typedef int8_t s8;
typedef uint8_t u8;
typedef int16_t s16;
typedef uint16_t u16;
typedef int32_t s32;
typedef uint32_t u32;
typedef int64_t s64;
typedef uint64_t u64;
typedef float f32;
typedef double f64;

enum { MAX = 1027, PAD = 64 };
static int bad;
static u64 seed = 88172645463325252ull;

static u64 rnd(void)
{
    seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
    return seed;
}

static _Alignas(64) u64 A[MAX + PAD], B[MAX + PAD], D[MAX + PAD], E[MAX + PAD];

static void fill(void)
{
    static const u64 edge[] = { 0, 1, ~0ull, 0x8000000000000000ull, 0x7fffffffffffffffull, 0x80000000ull, 0x7fffffffull,
                                0x8000800080008000ull, 0x7fff7fff7fff7fffull, 0x8080808080808080ull, 0x00ff00ff00ff00ffull };
    int i;
    for (i = 0; i < MAX + PAD; i++) {
        A[i] = rnd() % 5 ? rnd() : edge[rnd() % (sizeof edge / sizeof edge[0])];
        B[i] = rnd() % 5 ? rnd() : edge[rnd() % (sizeof edge / sizeof edge[0])];
        if (rnd() % 3 == 0)
            A[i] >>= rnd() % 64;
    }
}

/* floating values a conversion to 32 bits has */
static void fillf(int dbl)
{
    int i;
    for (i = 0; i < MAX; i++) {
        double a = (double)(s32)rnd() / (1 << rnd() % 31), b = rnd() % 4 ? (double)(s32)rnd() / 3 : a;
        if (dbl)
            ((f64 *)A)[i] = a / 2, ((f64 *)B)[i] = b / 2;
        else
            ((f32 *)A)[i] = (f32)(a / 2), ((f32 *)B)[i] = (f32)(b / 2);
    }
}

static void check(const char *name, int n)
{
    if (memcmp(D, E, sizeof D))
        bad++, printf("%s: wrong at length %d\n", name, n);
}

/* R d[i] = X of T a[i], T b[i] */
#define LOOP(name, R, T, X) \
static __attribute__((noinline)) void name##_v(R *restrict d, const T *restrict a, const T *restrict b, int n, int x, int y) \
{ int i; for (i = 0; i < n; i++) { X; } } \
static __attribute__((noinline)) void name##_s(R *restrict d, const T *restrict a, const T *restrict b, int n, int x, int y) \
{ volatile int i; for (i = 0; i < n; i++) { X; } } \
static void name(void) \
{ \
    int n; \
    for (n = 0; n <= 71; n++) { \
        int m = n == 71 ? MAX / 4 : n; \
        memset(D, 0x55, sizeof D), memset(E, 0x55, sizeof E); \
        name##_v((R *)D + 1, (const T *)A + 1, (const T *)B + 2, m, 5, 3); \
        name##_s((R *)E + 1, (const T *)A + 1, (const T *)B + 2, m, 5, 3); \
        check(#name, m); \
    } \
}

/* and one value: V r = I, then X for each i */
#define REDUCE(name, V, I, T, X) \
static __attribute__((noinline)) V name##_v(const T *restrict a, const T *restrict b, int n) \
{ V r = I; int i; for (i = 0; i < n; i++) { X; } return r; } \
static __attribute__((noinline)) V name##_s(const T *restrict a, const T *restrict b, int n) \
{ V r = I; volatile int i; for (i = 0; i < n; i++) { X; } return r; } \
static void name(void) \
{ \
    int n; \
    for (n = 0; n <= 71; n++) { \
        int m = n == 71 ? MAX / 4 : n; \
        V v = name##_v((const T *)A + 1, (const T *)B + 2, m), s = name##_s((const T *)A + 1, (const T *)B + 2, m); \
        if (memcmp(&v, &s, sizeof v)) \
            bad++, printf("%s: wrong at length %d\n", #name, m); \
    } \
}

/* one operand */
LOOP(neg8, s8, s8, d[i] = -a[i])
LOOP(neg16, s16, s16, d[i] = -a[i])
LOOP(neg32, u32, u32, d[i] = -a[i])
LOOP(neg64, u64, u64, d[i] = -a[i])
LOOP(not8, u8, u8, d[i] = ~a[i])
LOOP(not16, u16, u16, d[i] = ~a[i])
LOOP(not32, u32, u32, d[i] = ~a[i])
LOOP(not64, u64, u64, d[i] = ~a[i])
LOOP(notwide, u64, u32, d[i] = ~a[i])
LOOP(negwide, u64, u32, d[i] = -a[i])
LOOP(swap16, u16, u16, d[i] = __builtin_bswap16(a[i]))
LOOP(swap16by, u16, u16, d[i] = (u16)(a[i] << 8 | a[i] >> 8))
LOOP(swap32, u32, u32, d[i] = __builtin_bswap32(a[i]))
LOOP(swap64, u64, u64, d[i] = __builtin_bswap64(a[i]))
LOOP(rol16, u16, u16, d[i] = (u16)(a[i] << 3 | a[i] >> 13))
LOOP(rol32, u32, u32, d[i] = a[i] << 7 | a[i] >> 25)
LOOP(ror64, u64, u64, d[i] = a[i] >> 11 | a[i] << 53)
LOOP(rolv32, u32, u32, d[i] = a[i] << (b[i] & 31) | a[i] >> (-b[i] & 31))
LOOP(rorv32, u32, u32, d[i] = a[i] >> (b[i] & 31) | a[i] << (-b[i] & 31))
LOOP(rolv64, u64, u64, d[i] = a[i] << (b[i] & 63) | a[i] >> (-b[i] & 63))
LOOP(rorv64, u64, u64, d[i] = a[i] >> (b[i] & 63) | a[i] << (-b[i] & 63))
LOOP(pop8, u8, u8, d[i] = __builtin_popcount(a[i]))
LOOP(pop32, u32, u32, d[i] = __builtin_popcount(a[i]))
LOOP(pop64, u64, u64, d[i] = __builtin_popcountll(a[i]))
LOOP(clz32, u32, u32, d[i] = a[i] ? __builtin_clz(a[i]) : 32)
LOOP(clz64, u64, u64, d[i] = a[i] ? __builtin_clzll(a[i]) : 64)
LOOP(ctz32, u32, u32, d[i] = a[i] ? __builtin_ctz(a[i]) : 32)
LOOP(ctz64, u64, u64, d[i] = a[i] ? __builtin_ctzll(a[i]) : 64)
LOOP(clzone, u32, u32, d[i] = __builtin_clz(a[i] | 1))
LOOP(ctztop, u8, u64, d[i] = __builtin_ctzll(a[i] | 1ull << 63))

/* shifts by a variable, narrow lanes and wide ones */
LOOP(shl8, u8, u8, d[i] = a[i] << (b[i] & 7))
LOOP(shr8, u8, u8, d[i] = a[i] >> (b[i] & 7))
LOOP(sar8, s8, s8, d[i] = a[i] >> (b[i] & 7))
LOOP(shl16, u16, u16, d[i] = a[i] << (b[i] & 15))
LOOP(shr16, u16, u16, d[i] = a[i] >> (b[i] & 15))
LOOP(sar16, s16, s16, d[i] = a[i] >> (b[i] & 15))
LOOP(shr16far, u16, u16, d[i] = a[i] >> (b[i] & 31))
LOOP(sar16far, s16, s16, d[i] = a[i] >> (b[i] & 31))
LOOP(shl32, u32, u32, d[i] = a[i] << (b[i] & 31))
LOOP(sar32, s32, s32, d[i] = a[i] >> (b[i] & 31))
LOOP(shr64, u64, u64, d[i] = a[i] >> (b[i] & 63))
LOOP(sar64, s64, s64, d[i] = a[i] >> (b[i] & 63))
LOOP(shlone, u32, u32, d[i] = 1u << (a[i] & 31))
LOOP(sarx, s32, s32, d[i] = a[i] >> x << y)

/* products and widths */
LOOP(mulsx, s64, s32, d[i] = (s64)a[i] * b[i])
LOOP(mulzx, u64, u32, d[i] = (u64)a[i] * b[i])
LOOP(mulsx16, s32, s16, d[i] = a[i] * b[i])
LOOP(mul8, u8, u8, d[i] = a[i] * b[i])
LOOP(mul64, u64, u64, d[i] = a[i] * b[i])
LOOP(divm4, s32, s32, d[i] = a[i] / -4)
LOOP(rem10, s32, s32, d[i] = a[i] % 10)
LOOP(remm7, s32, s32, d[i] = a[i] % -7)
LOOP(widen8, s64, s8, d[i] = a[i] + b[i])
LOOP(narrow64, u8, u64, d[i] = a[i] - b[i])
LOOP(lessnot, u32, u32, d[i] = ~a[i] & b[i])

/* selections and comparisons as values */
LOOP(selwide, u64, u32, d[i] = a[i] < b[i] ? a[i] : 7u)
LOOP(selsum, u64, u32, d[i] = a[i] < b[i] ? a[i] + 1 : b[i] ^ 9)
LOOP(clamp, u8, s32, d[i] = a[i] < 0 ? 0 : a[i] > 255 ? 255 : a[i])
LOOP(clamp16, s16, s32, d[i] = a[i] < -32768 ? -32768 : a[i] > 32767 ? 32767 : a[i])
LOOP(cmp8, u8, s8, d[i] = a[i] <= b[i])
LOOP(cmp64, u64, s64, d[i] = a[i] > b[i])
LOOP(both, u32, s32, d[i] = a[i] > 0 && b[i] < 0)
LOOP(store, u32, s32, if (a[i] > b[i]) d[i] = a[i] - b[i])
LOOP(store8, u8, s8, if (a[i] != b[i]) d[i] = a[i])
LOOP(isneg, u32, s32, d[i] = a[i] < 0 ? b[i] : 0)

/* arrays walked down, addresses of several terms, strides */
LOOP(down8, u8, u8, d[n - 1 - i] = a[i] + 1)
LOOP(down16, u16, u16, d[i] = a[n - 1 - i] ^ b[i])
LOOP(down32, u32, u32, d[n - 1 - i] = a[n - 1 - i] + b[i])
LOOP(down64, u64, u64, d[i] = a[n - 1 - i])
LOOP(terms, u32, u32, d[i] = a[i + x + y] + b[i + x - y])
LOOP(twice, u32, u32, d[i] = a[i + x + x] - a[i + x])
LOOP(cancel, u32, u32, d[i] = a[i + x - x] - b[x + i - y])
LOOP(unsig, u32, u32, d[(u32)i] = a[(u32)i + 3u])
LOOP(stride2, u32, u32, d[i] = a[2 * i] + a[2 * i + 1])
LOOP(stride3, u16, u16, d[i] = a[3 * i] + a[3 * i + 2])
LOOP(counter, u64, u32, d[i] = i * 3 + a[i])

/* floating lanes, of both widths and from and to integers */
LOOP(minf, f32, f32, d[i] = a[i] < b[i] ? a[i] : b[i])
LOOP(maxf, f32, f32, d[i] = a[i] > b[i] ? a[i] : b[i])
LOOP(mind, f64, f64, d[i] = b[i] > a[i] ? a[i] : b[i])
LOOP(maxd, f64, f64, d[i] = b[i] < a[i] ? a[i] : b[i])
LOOP(negf, f32, f32, d[i] = -a[i])
LOOP(absd, f64, f64, d[i] = a[i] < 0 ? -a[i] : a[i])
LOOP(f2d, f64, f32, d[i] = a[i] * (f64)b[i])
LOOP(d2f, f32, f64, d[i] = a[i] + b[i])
LOOP(f2i, s32, f32, d[i] = a[i])
LOOP(d2i, s32, f64, d[i] = a[i])
LOOP(f2l, s64, f32, d[i] = a[i])
LOOP(d2l, s64, f64, d[i] = a[i])
LOOP(f2b, s8, f32, d[i] = a[i] > -100 && a[i] < 100 ? (int)a[i] : 1)
LOOP(i2f, f32, s32, d[i] = a[i])
LOOP(i2d, f64, s32, d[i] = a[i])
LOOP(u2f, f32, u32, d[i] = a[i])
LOOP(u2d, f64, u32, d[i] = a[i])
LOOP(l2d, f64, s64, d[i] = a[i])
LOOP(l2f, f32, s64, d[i] = a[i])
LOOP(b2f, f32, u8, d[i] = a[i] * 0.5f)
LOOP(h2d, f64, s16, d[i] = a[i] / 3.0)

REDUCE(sum8, int, 0, s8, r += a[i])
REDUCE(sum16u, u32, 7, u16, r += a[i])
REDUCE(sum32wide, s64, 0, s32, r += a[i])
REDUCE(dot16, u32, 0, s16, r += (u32)(a[i] * b[i]))
REDUCE(dot8, int, 0, u8, r += a[i] * b[i])
REDUCE(sad8, u32, 0, u8, r += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i])
REDUCE(sumif, u32, 0, s32, if (a[i] > b[i]) r += a[i])
REDUCE(countif, int, 0, s8, r += a[i] == b[i] || a[i] < 0)
REDUCE(min32, s32, 5, s32, if (a[i] < r) r = a[i])
REDUCE(max32, u32, 5, u32, r = a[i] > r ? a[i] : r)
REDUCE(max64, s64, 0, s64, r = a[i] > r ? a[i] : r)
REDUCE(min8, int, 100, s8, r = a[i] < r ? a[i] : r)
REDUCE(xor64, u64, 1, u64, r ^= a[i] & b[i])
REDUCE(or16, u32, 0, u16, r |= a[i] ^ b[i])
REDUCE(popall, u64, 0, u64, r += __builtin_popcountll(a[i]))
REDUCE(mulall, u32, 1, u32, r *= a[i] | 1)

#if MASKS
#define CK(what, x, y) do { if (memcmp(&(x), &(y), sizeof(y))) bad++, printf("masks: %s wrong\n", what); } while (0)

/* k ? c : e lanes of a comparison of a and b with each predicate */
#define PICK(name, P, C) \
static __attribute__((noinline)) __m256 name##_1(__m256 a, __m256 b) { return _mm256_mask_blend_ps(_mm256_cmp_ps_mask(a, b, P), b, a); } \
static __attribute__((noinline)) __m256 name##_2(__m256 a, __m256 b) { return _mm256_mask_blend_ps(_mm256_cmp_ps_mask(a, b, P), a, b); } \
static __attribute__((noinline)) __m256d name##_3(__m256d a, __m256d b) { return _mm256_mask_blend_pd(_mm256_cmp_pd_mask(a, b, P), b, a); } \
static void name(__m256 a, __m256 b, __m256d g, __m256d h) \
{ \
    union { __m256 v; f32 f[8]; } p = { a }, q = { b }, r, s; \
    union { __m256d v; f64 f[4]; } pp = { g }, qq = { h }, rr; \
    __m256 x = name##_1(a, b), y = name##_2(a, b); \
    __m256d z = name##_3(g, h); \
    volatile int i; \
    for (i = 0; i < 8; i++) { \
        volatile f32 v = p.f[i], w = q.f[i]; \
        r.f[i] = v C w ? v : w, s.f[i] = v C w ? w : v; \
    } \
    for (i = 0; i < 4; i++) { \
        volatile f64 v = pp.f[i], w = qq.f[i]; \
        rr.f[i] = v C w ? v : w; \
    } \
    CK(#name " 1", x, r); CK(#name " 2", y, s); CK(#name " 3", z, rr); \
}
PICK(lt_os, _CMP_LT_OS, <)
PICK(lt_oq, _CMP_LT_OQ, <)
PICK(gt_os, _CMP_GT_OS, >)
PICK(gt_oq, _CMP_GT_OQ, >)

#define FN static __attribute__((noinline))
FN __mmask8 neg_k(__m256i a) { return _mm256_cmplt_epi32_mask(a, _mm256_setzero_si256()); }
FN __mmask32 neg_kb(__m256i a) { return _mm256_cmplt_epi8_mask(a, _mm256_setzero_si256()); }
FN __mmask8 back_k(__mmask8 k) { __m256i v = _mm256_movm_epi32(k); return _mm256_test_epi32_mask(v, v); }
FN __mmask8 back2_k(__mmask8 k) { return _mm256_movepi32_mask(_mm256_movm_epi32(k)); }
FN __mmask32 back3_k(__mmask32 k) { return _mm256_movepi8_mask(_mm256_movm_epi8(k)); }
FN __mmask8 nonzero_k(__m256i a, __m256i b) { return _mm256_cmpneq_epi32_mask(_mm256_and_si256(a, b), _mm256_setzero_si256()); }
FN __mmask8 zero_k(__m256i a) { return _mm256_cmpeq_epi32_mask(_mm256_setzero_si256(), a); }
FN __m256i all_add(__m256i c, __m256i a, __m256i b) { return _mm256_mask_add_epi32(c, 0xff, a, b); }
FN __m256i all_addz(__m256i a, __m256i b) { return _mm256_maskz_sub_epi32(0xff, a, b); }
FN __m256i all_blend(__m256i a, __m256i b) { return _mm256_mask_blend_epi32(0xff, a, b); }
FN __mmask8 all_cmp(__m256i a, __m256i b) { return _mm256_mask_cmpgt_epi32_mask(0xff, a, b); }
FN __m256i into_zero(__mmask8 k, __m256i a, __m256i b) { return _mm256_mask_add_epi32(_mm256_setzero_si256(), k, a, b); }
FN __m256i blend_zero(__mmask8 k, __m256i a) { return _mm256_mask_blend_epi32(k, _mm256_setzero_si256(), a); }
FN __m256i blend_zero16(__mmask16 k, __m256i a) { return _mm256_mask_blend_epi16(k, _mm256_setzero_si256(), a); }
FN __m256i add_some(__mmask8 k, __m256i a, __m256i b) { return _mm256_add_epi32(a, _mm256_maskz_mov_epi32(k, b)); }
FN __m256i sub_some(__mmask8 k, __m256i a, __m256i b) { return _mm256_sub_epi32(a, _mm256_maskz_mov_epi32(k, b)); }
FN __m256i only_a(__m256i a, __m256i b, __m256i c) { return _mm256_ternarylogic_epi32(a, b, c, 0xf0); }
FN __m256i only_b(__m256i a, __m256i b, __m256i c) { return _mm256_ternarylogic_epi32(a, b, c, 0xcc); }
FN __m256i only_c(__m256i a, __m256i b, __m256i c) { return _mm256_ternarylogic_epi32(a, b, c, 0xaa); }
FN __m256i absorbs(__m256i a, __m256i b) { return _mm256_or_si256(a, _mm256_and_si256(a, b)); }
FN __m256i no_bits(__m256i a, __m256i b) { return _mm256_and_si256(_mm256_and_si256(a, b), _mm256_andnot_si256(a, b)); }

typedef union { __m256i v; s32 i[8]; s8 b[32]; u16 h[16]; } V8;

static void masks(void)
{
    static const f32 fs[] = { 0.f, -0.f, 1.f, -1.f, 2.5f, __inf__, -__inf__, 0.f };
    int t;
    for (t = 0; t < 200; t++) {
        union { __m256 v; f32 f[8]; u32 u[8]; } a, b;
        union { __m256d v; f64 f[4]; u64 u[4]; } g, h;
        V8 x, y, z, w, e;
        u32 k = rnd() & 0xff, kk = rnd(), m;
        volatile int i;
        for (i = 0; i < 8; i++) {
            a.f[i] = fs[rnd() % 8], b.f[i] = fs[rnd() % 8];
            if (rnd() % 6 == 0)
                a.u[i] = 0x7fc00001;
            if (rnd() % 6 == 0)
                b.u[i] = 0x7fc00002;
            x.i[i] = A[t * 5 + i], y.i[i] = rnd() % 4 ? B[t * 5 + i] : x.i[i], z.i[i] = rnd();
            if (rnd() % 4 == 0)
                x.i[i] = 0;
        }
        for (i = 0; i < 4; i++) {
            g.f[i] = fs[rnd() % 8], h.f[i] = fs[rnd() % 8];
            if (rnd() % 6 == 0)
                g.u[i] = 0x7ff8000000000001;
        }
        lt_os(a.v, b.v, g.v, h.v), lt_oq(a.v, b.v, g.v, h.v), gt_os(a.v, b.v, g.v, h.v), gt_oq(a.v, b.v, g.v, h.v);
#define KS(what, N, call, cond) do { u32 got = call; for (m = 0, i = 0; i < N; i++) m |= (u32)!!(cond) << i; CK(what, got, m); } while (0)
#define VS(what, call, val) do { w.v = call; for (i = 0; i < 8; i++) e.i[i] = val; CK(what, w, e); } while (0)
        KS("neg_k", 8, neg_k(x.v), x.i[i] < 0);
        KS("neg_kb", 32, neg_kb(x.v), x.b[i] < 0);
        KS("back_k", 8, back_k(k), k >> i & 1);
        KS("back2_k", 8, back2_k(k), k >> i & 1);
        KS("back3_k", 32, back3_k(kk), kk >> i & 1);
        KS("nonzero_k", 8, nonzero_k(x.v, y.v), x.i[i] & y.i[i]);
        KS("zero_k", 8, zero_k(x.v), !x.i[i]);
        KS("all_cmp", 8, all_cmp(x.v, y.v), x.i[i] > y.i[i]);
        VS("all_add", all_add(z.v, x.v, y.v), (u32)x.i[i] + y.i[i]);
        VS("all_addz", all_addz(x.v, y.v), (u32)x.i[i] - y.i[i]);
        VS("all_blend", all_blend(x.v, y.v), y.i[i]);
        VS("into_zero", into_zero(k, x.v, y.v), k >> i & 1 ? (u32)x.i[i] + y.i[i] : 0);
        VS("blend_zero", blend_zero(k, x.v), k >> i & 1 ? x.i[i] : 0);
        VS("add_some", add_some(k, x.v, y.v), (u32)x.i[i] + (k >> i & 1 ? y.i[i] : 0));
        VS("sub_some", sub_some(k, x.v, y.v), (u32)x.i[i] - (k >> i & 1 ? y.i[i] : 0));
        VS("only_a", only_a(x.v, y.v, z.v), x.i[i]);
        VS("only_b", only_b(x.v, y.v, z.v), y.i[i]);
        VS("only_c", only_c(x.v, y.v, z.v), z.i[i]);
        VS("absorbs", absorbs(x.v, y.v), x.i[i]);
        VS("no_bits", no_bits(x.v, y.v), 0);
        w.v = blend_zero16(kk, x.v);
        for (i = 0; i < 16; i++)
            e.h[i] = kk >> i & 1 ? x.h[i] : 0;
        CK("blend_zero16", w, e);
    }
}
#endif

int main(void)
{
    int t;
    for (t = 0; t < 3; t++) {
        fill();
        neg8(), neg16(), neg32(), neg64(), not8(), not16(), not32(), not64(), notwide(), negwide();
        swap16(), swap16by(), swap32(), swap64(), rol16(), rol32(), ror64(), rolv32(), rorv32(), rolv64(), rorv64();
        pop8(), pop32(), pop64(), clz32(), clz64(), ctz32(), ctz64(), clzone(), ctztop();
        shl8(), shr8(), sar8(), shl16(), shr16(), sar16(), shr16far(), sar16far();
        shl32(), sar32(), shr64(), sar64(), shlone(), sarx();
        mulsx(), mulzx(), mulsx16(), mul8(), mul64(), divm4(), rem10(), remm7(), widen8(), narrow64(), lessnot();
        selwide(), selsum(), clamp(), clamp16(), cmp8(), cmp64(), both(), store(), store8(), isneg();
        down8(), down16(), down32(), down64(), terms(), twice(), cancel(), unsig(), stride2(), stride3(), counter();
        i2f(), i2d(), u2f(), u2d(), l2d(), l2f(), b2f(), h2d();
        sum8(), sum16u(), sum32wide(), dot16(), dot8(), sad8(), sumif(), countif(), min32(), max32(), max64(), min8();
        xor64(), or16(), popall(), mulall();
#if MASKS
        masks();
#endif
        fillf(0);
        minf(), maxf(), negf(), f2d(), f2i(), f2l(), f2b();
        fillf(1);
        mind(), maxd(), absd(), d2f(), d2i(), d2l();
    }
    printf("lanes: %d wrong\n", bad);
    return bad != 0;
}
