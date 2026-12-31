/* andn and blsi of constants, moves that go round, gotos to a known label, a sum left in its operand's register,
 * products of a counter, bits stored apart and read whole. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#if defined(__BMI__) && defined(__SSE2__)
#include <immintrin.h>
#define ANDN(a, b) _andn_u32(a, b)
#define ANDN64(a, b) _andn_u64(a, b)
#define BLSI(a) __blsi_u32(a)
#define BLSI64(a) __blsi_u64(a)
#else
#define ANDN(a, b) (~(a) & (b))
#define ANDN64(a, b) (~(a) & (b))
#define BLSI(a) ((a) & (0u - (a)))
#define BLSI64(a) ((a) & (0ull - (a)))
#endif
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int32_t i32; typedef int64_t i64;
#define N __attribute__((noinline))
#define M 300
static u32 v0[M], v1[M]; static i32 w0[M]; static u16 h0[M], h1[M]; static i64 q0[M], q1[M];

/* not, blsi: of constants, and written alone */
N static u32 nots(u32 x) { return ANDN(x, 0xffffffffu); }
N static u64 nots64(u64 x) { return ANDN64(x, ~0ull); }
N static u32 consts(u32 x) { return ANDN(5u, x) + BLSI(40u) * 3 + ANDN(9u, 77u) + (u32)BLSI64(1ull << 40 | 1ull << 33) + (u32)(ANDN64(3ull, 1ull << 40 | 7) >> 2); }
N static void vnots(int n) { for (int i = 0; i < n; i++) v0[i] = ANDN(v0[i], v1[i] * 3) + BLSI(v1[i]); }

/* 16-bit rotates read as 32 bits */
N static void rot_wide(int n) { for (int i = 0; i < n; i++) v0[i] = __builtin_rotateleft16(h1[i], 5); }
N static u32 rot_sum(int n) { u32 s = 0; for (int i = 0; i < n; i++) s += __builtin_rotateright16(h1[i], 3); return s; }
N static u32 rot_sum8(int n) { u32 s = 0; for (int i = 0; i < n; i++) s += __builtin_bswap16(h1[i]); return s; }

/* a parallel move that goes round, and tail calls */
N static u64 six(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { return a + b * 3 + c * 5 + d * 7 + e * 11 + f * 13; }
N static u64 turned(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { return six(b, a, d, e, c, f); }
N static u64 turned2(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f) { return six(f, e, d, c, b, a); }
N static u64 rounds(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, int n)
{
    for (int i = 0; i < n; i++) {
        u64 t = a; a = b, b = c, c = d, d = e, e = f, f = t;
        if (i & 1) t = a, a = d, d = t;
        a += i;
    }
    return six(a, b, c, d, e, f);
}

/* computed gotos to a label known */
N static int known(int x)
{
    void *p = &&one;
    if (x > 5) x += 3;
    goto *p;
one:
    x *= 7;
    p = x > 50 ? &&two : &&three;
    goto *p;
two: return x - 1;
three: return x + 1;
}

/* a sum or difference left in the other operand's register, bits masked */
N static u64 subs(u64 a, u64 b, int n) { for (int i = 0; i < n; i++) { b = a - b; a = b * 5 - a; b ^= a >> 7; } return a ^ b * 3; }
N static u32 masks(u32 n) { n = 0x12345678u & ((1u << (n & 31)) - 1); return n * 3; }
N static u64 masks64(u64 n) { n = 0x123456789abcdefull & ((1ull << (n & 63)) - 1); return n * 3; }
N static u64 mask_loop(u64 n, int c) { u64 s = 0; for (int i = 0; i < c; i++) { n = (n + i) & 63; u64 m = 0xfedcba9876543210ull & ((1ull << n) - 1); s = s * 3 + m; n += m; } return s; }
N static int over(int a, int *r) { int c = 0; for (int i = 0; i < 8; i++) { c += __builtin_add_overflow(a, a, &a); a ^= 3; } *r = a; return c; }
N static int over64(i64 a, i64 *r) { int c = 0; for (int i = 0; i < 8; i++) { if (__builtin_add_overflow(a, a, &a)) c++; a ^= 3; } *r = a; return c; }

/* a value tested before the frame is made */
N static int early(u32 x) { if (__builtin_popcount(x) > 20) return 3; printf("%u ", x); return (int)x; }
N static int early2(u32 x, u32 y) { if (x * y == 100) return 0; printf("%u ", x); return (int)(x + y); }
N static int early3(u64 x) { if (__builtin_bswap64(x) >> 56 == 7) return 1; printf("%llu ", (unsigned long long)x); return 2; }

/* constants on the ways of a test made of constants */
N static int pass(int x)
{
    int a, r;
    if (x > 3) a = 0; else { printf("low "); a = x + 1; }
    r = 200;
    if (a) r = pass(9) + a;
    return r;
}
N static int pass2(int x)
{
    int a = 0, r = 7;
    for (int i = 0; i < 4; i++) {
        if (x & 1) a = 1; else if (x & 2) a = w0[i] > 3; else a = 0;
        r = a ? 40 : r * 3;
        x >>= 1;
    }
    return r + a;
}

/* a static function which does not always return a value */
N static long long sometimes(int x) { if (x > 2) return x * 3; w0[1] = x; }
N static long long none_used(int x) { sometimes(x); return x > 2 ? sometimes(x + 1) : -1; }

/* products of a counter in a loop, and what is taken from them */
N static u64 steps(u64 n, u64 k, u64 a, u64 b) { u64 s = 0; for (u64 i = 0; i < n; i++) s ^= i * 100003 * k; for (u64 i = 0; i < n; i++) s ^= (a - i * k) + b; for (u64 i = 0; i < n; i++) s ^= (a - (i + 3) * k) - b, s += s >> 3; return s; }
N static i64 steps2(i64 n, i64 k, i64 a, i64 b, i64 *p) { u64 s = 0; for (i64 i = 0; i < n; i++) { i64 e = a - i * k; s ^= b - e; p[i] += s; } return s; }
N static u64 steps3(u64 n, u64 k) { u64 s = 0; for (u64 i = 0; i < n; i++) { u64 j = i * 24; s += (j * 11 + 5) * k ^ s >> 9; } return s; }

/* an address outside every object of the frame, in code not come to */
static void use(void *p) { memset(p, 1, 4); }
N static int outside(int n) { int t[4] = { 1, 2, 3, 4 }; if (n > 1000) use((char *)t - 200); return t[n & 3] + t[1]; }

/* bits of one value stored apart and read whole */
struct two { u32 lo, hi; };
struct four { u16 a, b; u32 c; };
N static u64 joined(u64 x) { struct two t = { (u32)x, (u32)(x >> 32) }, u = t; u64 r; memcpy(&r, &u, 8); return r * 3; }
N static struct two apart(u64 x) { struct two t; t.hi = x >> 32; t.lo = (u32)x; return t; }
N static struct four apart4(u64 x) { struct four t; t.c = x >> 32; t.a = (u16)x; t.b = (u16)(x >> 16); return t; }
N static struct four apart5(u64 x) { struct four t; x &= 0xffffffffffull; t.c = (u32)(x >> 32); t.a = (u16)x; t.b = (u16)(x >> 16); return t; }

/* a frame's array with an index from outside, alone in its loop */
N static i64 alone(i64 n, i64 x) { i32 t[400]; for (int i = 0; i < 400; i++) t[i] = i * i; u64 s = 0; for (i64 i = 0; i < n; i++) s += t[i + x]; return s; }
N static u32 alone2(i64 n, int x) { u32 t[400]; for (int i = 0; i < 400; i++) t[i] = i * 7; u32 s = 0; for (i64 i = 0; i < n; i++) s ^= t[i + x]; return s; }

/* selects of 32 bits read as 64 */
N static u64 sel64(int n) { u64 s = 0; for (int i = 0; i < n; i++) { u32 a = (u32)q0[i] ^ 5, b = (u32)q1[i] + 3; u32 c = a > b ? a : b; s += c; } return s; }
N static void sel64b(int n) { for (int i = 0; i < n; i++) { u32 a = (u32)q0[i] * 3, b = (u32)q1[i] * 5; q0[i] = (u64)(w0[i] > 3 ? a : b); } }
N static u64 sel64c(int n) { u64 s = 0; for (int i = 0; i < n; i++) { u32 a = v0[i] + v1[i], b = v0[i] * v1[i]; s += w0[i] > 3 ? a : b; } return s; }

/* a shift by a count made in %cl, while %rax is taken; words for copysign */
N static u32 one(u32 a) { return a * 3; }
N static u32 shifts(u32 x, u32 n) { u32 r = one(n) + (x <<= (n + 1) & 31); r ^= x; r += one(x) ^ (x >>= (n * 3) & 31); return r + x; }
N static double signs(double a, double b, double c) { return __builtin_copysign(a, b) + __builtin_copysign(b * 2, c - a) * __builtin_fabs(c); }
N static float signsf(float a, float b, float c) { float x = __builtin_copysignf(a, b), y = -__builtin_fabsf(c); return __builtin_copysignf(x, y) + __builtin_copysignf(y, x + c); }

/* a label in the part that does not run */
N static _Noreturn void stop(void) { for (;;) ; }
N static int landing(int x)
{
    static const void *const at[] = { &&a, &&b, &&c };
    goto *at[x % 3];
a: return x + 1;
b: return x * 2;
c: if (x > 100) return 5;
   stop();
}
N static int landing2(const u8 *p)
{
    static const void *const at[] = { &&add, &&twice, &&bad, &&end };
    int x = 1;
    goto *at[*p++];
add: x += *p++; goto *at[*p++];
twice: x *= 2; goto *at[*p++];
bad: stop();
end: return x;
}

static u64 hash(void)
{
    u64 h = 1;
#define H(a) for (size_t i = 0; i < sizeof a; i++) h = h * 0x100000001b3ull ^ ((u8 *)a)[i]
    H(v0); H(v1); H(w0); H(h0); H(h1); H(q0); H(q1);
    return h;
}
static u32 seed;
static u32 rnd(void) { seed = seed * 1103515245 + 12345; return seed >> 12; }
static void fill(void)
{
    seed = 12345;
    for (int i = 0; i < M; i++) {
#define R rnd()
        h0[i] = R, h1[i] = R, w0[i] = (i32)R - 500000, v0[i] = R * 4099, v1[i] = R & R, q0[i] = (i64)R * 77777 - 9999999999, q1[i] = (i64)R * 7777 - 999999999;
    }
}
#define DO(x) fill(), x, printf("%s %d %016llx\n", #x, n, (unsigned long long)hash())
#define VAL(x) fill(), printf("%s %d %lld\n", #x, n, (long long)(x))
int main(void)
{
    static const int counts[] = { 0, 1, 3, 7, 16, 31, 62, 150, 270 };
    for (int k = 0; k < 9; k++) {
        int n = counts[k], r = 0; i64 q = 0;
        VAL(nots(n)); VAL(nots64(n)); VAL(consts(n)); DO(vnots(n)); DO(rot_wide(n)); VAL(rot_sum(n)); VAL(rot_sum8(n));
        VAL(turned(n, 2, 3, 4, 5, 6)); VAL(turned2(n, 2, 3, 4, 5, 6)); VAL(rounds(1, 2, 3, 4, 5, 6, n));
        VAL(known(n)); VAL(subs(n, 77, n)); VAL(masks(n)); VAL(masks64(n)); VAL(mask_loop(n, n));
        VAL(over(n << 20, &r)); VAL(r); VAL(over64((i64)n << 50, &q)); VAL(q);
        VAL(early(~0u << (n & 15))); VAL(early2(n, 100)); VAL(early3(n)); VAL(pass(n)); VAL(pass2(n)); VAL(none_used(n));
        VAL(steps(n, 12345678901ull, 99, 1ull << 60)); VAL(steps2(n, 777, n, 5, q0)); VAL(steps3(n, 0x9e3779b97f4a7c15ull)); VAL(outside(n));
        VAL(joined(n * 0x123456789ull)); struct two t = apart(n * 0x123456789ull); VAL(t.lo ^ (u64)t.hi << 20);
        struct four f = apart4(n * 0x123456789abull); VAL(f.a ^ (u64)f.b << 20 ^ (u64)f.c << 30); f = apart5(n * 0x123456789abull); VAL(f.a ^ (u64)f.b << 20 ^ (u64)f.c << 30);
        VAL(alone(n, 9)); VAL(alone2(n, 11)); VAL(sel64(n)); DO(sel64b(n)); VAL(sel64c(n)); VAL(shifts(n, n));
        VAL(signs(n, -3, 5) * 16); VAL(signsf(n, 3, -5) * 16); VAL(landing(n % 3 == 2 ? 101 : n));
    }
    { static const u8 code[] = { 0, 5, 1, 0, 9, 1, 1, 3 }; printf("%d\n", landing2(code)); }
    return 0;
}
