/* Bits of one value stored apart and read whole; constants known only after the calls are made inline; what a static
 * function returns on ways that end without a value; products of an affine value; a value only tested. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t i64;
#define N __attribute__((noinline))
#if defined(__BMI__) && defined(__SSE2__)
#include <immintrin.h>
#define ANDN(a, b) _andn_u32(a, b)
#define ANDN64(a, b) _andn_u64(a, b)
#define BLSI(a) _blsi_u32(a)
#define BLSI64(a) _blsi_u64(a)
#else
#define ANDN(a, b) (~(a) & (b))
#define ANDN64(a, b) (~(a) & (b))
#define BLSI(a) ((a) & (0u - (a)))
#define BLSI64(a) ((a) & (0ull - (a)))
#endif

struct four { u16 a, b, c, d; };
struct eight { u8 a, b, c, d, e, f, g, h; };
struct mixed { u32 a; u16 b, c; };
struct mixed2 { u16 a, b; u32 c; };
N static struct four four(u64 x) { struct four t; t.a = (u16)x, t.b = (u16)(x >> 16), t.c = (u16)(x >> 32), t.d = (u16)(x >> 48); return t; }
N static u64 four_whole(u64 x)
{
    struct four t = { (u16)x, (u16)(x >> 16), (u16)(x >> 32), (u16)(x >> 48) }, u = t;
    u64 r;
    memcpy(&r, &u, 8);
    return r * 3;
}
N static u64 four_back(u64 x) { struct four t; t.d = (u16)(x >> 48), t.c = (u16)(x >> 32), t.b = (u16)(x >> 16), t.a = (u16)x; struct four u = t; u64 r; memcpy(&r, &u, 8); return r + 1; }
N static u64 eight_whole(u64 x)
{
    struct eight t = { (u8)x, (u8)(x >> 8), (u8)(x >> 16), (u8)(x >> 24), (u8)(x >> 32), (u8)(x >> 40), (u8)(x >> 48), (u8)(x >> 56) }, u = t;
    u64 r;
    memcpy(&r, &u, 8);
    return r * 5;
}
N static u64 mixed_whole(u64 x) { struct mixed t = { (u32)x, (u16)(x >> 32), (u16)(x >> 48) }, u = t; u64 r; memcpy(&r, &u, 8); return r * 7; }
N static u64 mixed2_whole(u64 x) { struct mixed2 t = { (u16)x, (u16)(x >> 16), (u32)(x >> 32) }, u = t; u64 r; memcpy(&r, &u, 8); return r * 9; }
N static u64 or_whole(u64 x) { u64 lo = x & 0xffffffff, hi = x >> 32; return (hi << 32 | lo) ^ (x >> 48 << 48 | (x & 0xffffffffffffull)); }
N static struct mixed ret_mixed(u64 x) { struct mixed t; t.c = (u16)(x >> 48), t.a = (u32)x, t.b = (u16)(x >> 32); return t; }
N static u64 take(struct four t) { return t.a + t.b * 3u + t.c * 5ull + t.d * 7ull; }
N static u64 give(u64 x) { struct four t; t.a = (u16)x, t.b = (u16)(x >> 16), t.c = (u16)(x >> 32), t.d = (u16)(x >> 48); return take(t); }

static inline u32 andn_of(u32 k, u32 x) { return ANDN(k, x); }
static inline u64 andn_of64(u64 k, u64 x) { return ANDN64(k, x); }
static inline u32 blsi_of(u32 k) { return BLSI(k); }
static inline u64 blsi_of64(u64 k) { return BLSI64(k); }
N static u64 late_consts(u32 x)
{
    u32 k = 5;
    if (x > 3)
        x += k;
    return ANDN(k, 77u) + andn_of(k, x) + andn_of(k + 7, 99) * 3 + andn_of64(~3ull, x) + blsi_of(k * 8) * 5 + blsi_of64((u64)k << 33);
}
N static u32 late_loop(u32 x) { u32 k = 1, s = 0; for (int i = 0; i < 1; i++) k += 2; for (int i = 0; i < 4; i++) s += ANDN(k, x + i) + BLSI(k); return s; }

/* nothing returned on one way (and that result not read) */
static u32 shown;
N static long long some(int x) { if (x > 2) return x * 3; shown += x; }
N static long long some2(int x, long long y) { if (x > 2) return x + y; if (x > 1) { shown += x; } else return y; }
N static long long some_used(int x) { some(x); some2(x, 5); return (x > 2 ? some(x + 1) : -1) + (x > 2 ? some2(x, 7) : x < 2 ? some2(x, 9) : 0); }
N static double dsome(int x) { if (x > 2) return x * 3.0; return 0.5; }

/* a value only tested on the way on: the constant's way goes past the test */
N static int say(const char *s) { shown = shown * 3 + *s; return *s; }
N static int tested(int x) { int a, r; if (x > 3) a = 0; else { say("low"); a = x + 1; } r = 200; if (a) r = say("other") + x; return r; }
N static int tested2(int x) { int a, r = 0; if (x > 3) { say("a"); a = 0; } else if (x > 1) a = 7; else { say("b"); a = x + 1; } if (a) r = 100 + x; else r = 300; return r; }
N static int tested3(int x, int y) { int a, r; for (r = 0; x < 9; x++) { if (x > 3) a = 0; else { say("c"); a = x + y; } y = 200; if (a) y = say("d"); r += y; } return r; }
N static int tested4(int x) { int a, b; if (x & 1) a = 1, b = say("e"); else a = x > 6, b = 4; int k = 300; if (a) k = b; return k; }

/* products of a counter whose affine value is there before the product with a constant */
N static u64 products(u64 n, u64 k, const u64 *p) { u64 s = 0; for (u64 i = 0; i < n; i++) { u64 j = i * 11; if (p[i & 3] & 1) s ^= (j + 5) * k; else s += j; } return s; }
N static u64 products2(u64 n, u64 k, u64 m) { u64 s = 0; for (u64 i = 0; i < n; i++) { u64 j = i * 24; s ^= (j * 11 + m) * k; s += s >> 7; } return s; }
N static u64 products3(u64 n, u64 k)
{
    u64 s = 0, i = 0, j;
    if (!n)
        return 0;
    goto in;
use:
    s ^= (j + 5) * k;
    s = s << 3 | s >> 61;
    if (++i == n)
        return s;
in:
    j = i * 11;
    if (s & 8)
        s += 77;
    goto use;
}
N static u64 products4(u64 n, u64 k, u64 *p) { u64 s = 0; for (u64 i = 0; i < n; i++) { u64 j = (i * 11 + 3) * 7; p[i & 7] = j * k; s ^= (k - j * 13) * k; } return s; }

__attribute__((target_clones("default", "avx2"))) static N long long cloned(int x) { return x > 5 ? 77 + x : x * 2; }

static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
#define SAY(x) printf("%s %d %llx\n", #x, i, (unsigned long long)(x))
int main(void)
{
    static u64 p[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    for (int i = 0; i < 12; i++) {
        u64 x = 0x123456789abcdef1ull * (u64)(i * i + 1);
        struct four f = four(x); struct mixed m = ret_mixed(x);
        SAY(hash(&f, sizeof f)); SAY(hash(&m, sizeof m));
        SAY(four_whole(x)); SAY(four_back(x)); SAY(eight_whole(x)); SAY(mixed_whole(x)); SAY(mixed2_whole(x)); SAY(or_whole(x)); SAY(give(x));
        SAY(late_consts(i)); SAY(late_loop(i)); SAY(some_used(i)); SAY(dsome(i) * 2);
        SAY(tested(i)); SAY(tested2(i)); SAY(tested3(i, i)); SAY(tested4(i));
        SAY(products(i, x, p)); SAY(products2(i, x, i)); SAY(products3(i, x)); SAY(products4(i, x, p)); SAY(hash(p, sizeof p));
        SAY(cloned(i));
    }
    printf("%u\n", shown);
    return 0;
}
