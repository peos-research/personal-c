/* Integer values kept in the frame because calls and more values than registers stand between: read from there by
 * byte swaps, selects, prefetches, jumps and switches; bits of a constant; carries; loops the other way. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef unsigned __int128 u128;
typedef int32_t i32; typedef int64_t i64;
typedef u16 __attribute__((may_alias)) a16; typedef u32 __attribute__((may_alias)) a32; typedef u64 __attribute__((may_alias)) a64;
#define N __attribute__((noinline))

static u32 v0[300], v1[300]; static i32 w0[300], w1[300]; static float f0[300];
static u64 calls;
N static void nothing(void) { calls++; __asm__ volatile("" : : : "memory"); }
N static u64 mix(u64 a, u64 b) { return (a ^ b >> 7) * 0x100000001b3ull + b; }

/* swaps of what a call has pushed out of the registers, stored */
N static void swaps(void *p, u16 a, u32 b, u64 c, u16 d, u32 e, u64 f, u64 g, u64 h)
{
    u8 *q = p;
#define u16 a16
#define u32 a32
#define u64 a64
    nothing();
    *(u16 *)q = __builtin_bswap16(a), *(u32 *)(q + 4) = __builtin_bswap32(b), *(u64 *)(q + 8) = __builtin_bswap64(c);
    *(u16 *)(q + 2) = __builtin_bswap16(d), *(u32 *)(q + 16) = __builtin_bswap32(e), *(u64 *)(q + 24) = __builtin_bswap64(f);
    *(u64 *)(q + 32) = __builtin_bswap64(g), *(u64 *)(q + 40) = __builtin_bswap64(h);
    nothing();
    *(u16 *)(q + 48) = __builtin_bswap16(a), *(u32 *)(q + 52) = __builtin_bswap32(b), *(u64 *)(q + 56) = __builtin_bswap64(c);
    *(u16 *)(q + 50) = __builtin_bswap16(d), *(u32 *)(q + 20) = __builtin_bswap32(e), *(u64 *)(q + 64) = __builtin_bswap64(f);
#undef u16
#undef u32
#undef u64
}
N static u64 swaps16(u8 *q, u16 *r, int n)
{
    u16 a = r[0], b = r[1], c = r[2], d = r[3], e = r[4], f = r[5], g = r[6], h = r[7];
    u64 s = 0;
    for (int i = 0; i < n; i++) {
        s = mix(s, i);
#define PUT(k, x) *(a16 *)(q + k) = __builtin_bswap16(x)
        PUT(0, a), PUT(2, b), PUT(4, c), PUT(6, d), PUT(8, e), PUT(10, f), PUT(12, g), PUT(14, h);
#if 0
        *(u16 *)(q + 0) = __builtin_bswap16(a), *(u16 *)(q + 2) = __builtin_bswap16(b), *(u16 *)(q + 4) = __builtin_bswap16(c), *(u16 *)(q + 6) = __builtin_bswap16(d);
        *(u16 *)(q + 8) = __builtin_bswap16(e), *(u16 *)(q + 10) = __builtin_bswap16(f), *(u16 *)(q + 12) = __builtin_bswap16(g), *(u16 *)(q + 14) = __builtin_bswap16(h);
#endif
        q += 16;
    }
    return s + a + b + c + d + e + f + g + h;
}
/* prefetches of pointers kept in every kind of place; a choice by a condition kept over a call */
N static u64 fetch(const u8 *a, const u8 *b, const u8 *c, const u8 *d, const u8 *e, const u8 *f, const u8 *g, const u8 *h)
{
    u64 s = 1;
    for (int i = 0; i < 3; i++) {
        nothing();
        __builtin_prefetch(a), __builtin_prefetch(b, 1), __builtin_prefetch(c, 0, 0), __builtin_prefetch(d, 0, 1), __builtin_prefetch(e, 0, 2);
        __builtin_prefetch(f), __builtin_prefetch(g), __builtin_prefetch(h, 1, 3);
        s = mix(s, *a + *b * 3 + *c * 5 + *d * 7 + *e * 11 + *f * 13 + *g * 17 + *h * 19);
        a++, b++, c++, d++, e++, f++, g++, h++;
    }
    return s;
}
N static u64 choose(u64 a, u64 b, u64 c, u64 d, u64 e, u64 f, u64 g, u64 h)
{
    int p = a < b, q = c == d, r = (i64)e > (i64)f, t = g != h, u = a & 1, v = c > 9;
    nothing();
    u64 s = p ? a : b, w = q ? c : d, x = r ? e : f, y = t ? g : h;
    nothing();
    s += u ? w : x, w ^= v ? y : s, x += p ? w : y, y ^= q ? s : x;
    return mix(s, w) ^ mix(x, y) ^ p ^ q << 1 ^ r << 2 ^ t << 3 ^ u << 4 ^ v << 5;
}
N static double choosef(double a, double b, double c, double d, float e, float f)
{
    int p = a < b, q = c > d, r = e != f;
    nothing();
    double s = p ? a : b, t = q ? c : d; float u = r ? e : f;
    nothing();
    return (p ? t : s) * 3 + (q ? s : t) + (r ? u : e) + (p ? c : a);
}

/* an interpreter with more state than registers: where it goes next is in the frame too */
#define STATE(X) X(a) X(b) X(c) X(d) X(e) X(f) X(g) X(h) X(i) X(j) X(k) X(l) X(m) X(n) X(o) X(q) X(r) X(s)
N static u64 vm(const u8 *code, u64 a, u64 b)
{
    static const void *const at[] = { &&op0, &&op1, &&op2, &&op3, &&end };
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j, n = k + l, o = m ^ n, q = o + a, r = q ^ b, s = r + c;
    const void *next = at[*code++];
#define TURN(x, y, z) a += b ^ x, b += c, c ^= d + y, d += e, e ^= f, f += g ^ z, g ^= h, h += i, i ^= j, j += k, k ^= l, l += m, m ^= n, n += o, o ^= q, q += r, r ^= s, s += a
    goto *next;
op0: next = at[*code++]; TURN(s, r, q); a ^= 1; goto *next;
op1: next = at[*code++]; TURN(o, n, m); b *= 3; goto *next;
op2: next = at[*code++]; TURN(l, k, j); if (c & 4) goto op0; d ^= 9; goto *next;
op3: next = at[*code++]; TURN(i, h, g); e += 5; goto *next;
end:
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25 ^ n * 27 ^ o * 29 ^ q * 31 ^ r * 33 ^ s * 35;
}
N static int one_place(int x)
{
    const void *p = &&here;
    if (x & 1)
        x += 7;
    for (int i = 0; i < 3; i++) {
        goto *p;
here:
        x = x * 3 + i;
    }
    return x;
}
N static u64 table(const u8 *code, int count, u64 a, u64 b)
{
    u64 c = a * 3, d = b * 5, e = c * 7, f = d * 9, g = a ^ d, h = b ^ c, i = a + c, j = b + d, k = e ^ f, l = g + h, m = i ^ j;
    for (int z = 0; z < count; z++) {
        u64 op = mix(code[z], 0) / 0x100000001b3ull & 15;
        nothing();
        a += b, b ^= c, c += d, d ^= e, e += f, f ^= g, g += h, h ^= i, i += j, j ^= k, k += l, l ^= m, m += a;
        nothing();
        switch (op) {
        case 0: a ^= 5; break;
        case 1: b += 7; break;
        case 2: c ^= 9; break;
        case 3: d += e; break;
        case 4: e ^= f >> 3; break;
        case 5: f += 13; break;
        case 6: g ^= a; break;
        case 7: h += 17; break;
        }
        m += op;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ i * 17 ^ j * 19 ^ k * 21 ^ l * 23 ^ m * 25;
}

/* the low bits of a constant, their number where the result goes */
N static u32 id(u32 x) { return x + 1; }
N static u64 id64(u64 x) { return x + 1; }
N static u32 low(u32 n) { return id(0x9abcdef1u & ((1u << (n & 31)) - 1)); }
N static u64 low64(u64 n) { return id64(0x123456789abcdef1ull & ((1ull << (n & 63)) - 1)); }
N static u32 low_loop(u32 n) { for (int i = 0; i < 5; i++) n = 0x9abcdef1u & ((1u << (n & 31)) - 1); return n; }
N static u64 low_loop64(u64 n) { for (int i = 0; i < 5; i++) n = 0x123456789abcdef1ull & ((1ull << (n & 63)) - 1); return n; }

/* words of 128 bits given in other orders */
N static u128 less(u64 xl, u64 xh, u64 yh, u64 yl) { return ((u128)xh << 64 | xl) - ((u128)yh << 64 | yl); }
N static u128 less2(u64 yl, u64 xl, u64 yh, u64 xh) { return ((u128)xh << 64 | xl) - ((u128)yh << 64 | yl); }
N static u128 more(u64 xl, u64 xh, u64 yh, u64 yl) { return ((u128)xh << 64 | xl) + ((u128)yh << 64 | yl); }

/* loops */
N static void down_from(int n, int m) { for (int i = n; i >= m; i--) w0[(unsigned)i] = w1[(unsigned)i] + 2; }
N static void down_fromu(int n, int m) { for (int i = n; i > m; i--) v0[(unsigned)i] = v1[(unsigned)i] * 5; }
N static u32 down_sum(int n, int m) { u32 s = 0; for (int i = n; i >= m; i--) s += v1[(unsigned)i]; return s; }
N static int same_run(const float *p) { int n = 0; do { n++; p++; } while (p[0] == p[1]); return n; }
N static int same_run2(double a, double b) { int n = 0; do { n++; a += 1; b += n == 4 ? 2 : 1; } while (a == b); return n; }

/* or and other operations of bytes and shorts */
N static u8 or8(u8 a, u8 b) { a |= b; return a; }
N static void or_mem(u8 *p, u16 *q, u8 a, u16 b) { *p |= a, *q |= b, p[1] = p[0] | p[2], q[1] = q[0] | q[2]; }
N static u8 flags(u32 x, u32 y) { u8 f = x > y; f |= (u8)((x == y) << 1); f |= (u8)((x & 1) << 2); f |= (u8)((y > 7) << 3); return f; }
static u16 orred(u16 a, u16 b) { u16 c = a | b; c |= a >> 3; return c; }
N static u32 or16(u16 a, u16 b) { return orred(a, b) + orred(b, 5); }

static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
#define SAY(x) printf("%s %llx\n", #x, (unsigned long long)(x))
#define SAY2(x) do { u128 v = (x); printf("%s %llx %llx\n", #x, (unsigned long long)(v >> 64), (unsigned long long)v); } while (0)

int main(void)
{
    static _Alignas(16) u8 b[160] = { 0 };
    static u8 t[256];
    u32 r = 77;
    for (int i = 0; i < 256; i++) r = r * 1103515245 + 12345, t[i] = r >> 16;
    for (int i = 0; i < 300; i++) r = r * 1103515245 + 12345, v1[i] = r, w1[i] = (i32)(r >> 5), f0[i] = i < 20 ? 3 : i;
    swaps(b, 0x1234, 0x12345678, 0x123456789abcdefull, 0xfedc, 0xfedcba98, 0xfedcba9876543210ull, 5, ~7ull);
    SAY(hash(b, 80));
    u16 s[8]; memcpy(s, t, 16);
    SAY(swaps16(b, s, 5)); SAY(hash(b, 80));
    SAY(fetch(t, t + 9, t + 21, t + 33, t + 45, t + 57, t + 69, t + 81));
    SAY(choose(1, 2, 3, 3, 5, 6, 7, 8)); SAY(choose(9, 2, 30, 4, 50, 6, 70, 70));
    SAY(choosef(1, 2, 3, 4, 5, 6) * 8); SAY(choosef(10, 2, 30, 4, 50, 50) * 8);
    static const u8 code[] = { 0, 1, 2, 3, 0, 2, 1, 3, 3, 0, 1, 2, 2, 4, 4 };
    SAY(vm(code, 1, 2)); SAY(vm(code + 3, 77, 5)); SAY(one_place(3)); SAY(one_place(4));
    SAY(table(t, 50, 3, 4));
    for (int i = 0; i < 70; i += 9) { SAY(low(i)); SAY(low64(i)); SAY(low_loop(i)); SAY(low_loop64(i)); }
    SAY2(less(1, 2, 3, 4)); SAY2(less(9, 8, 7, 6)); SAY2(less2(1, 0, 3, 4)); SAY2(more(~0ull, 2, 3, 4));
    for (int n = 0; n < 40; n += 13) {
        memset(w0, 1, sizeof w0), memset(v0, 2, sizeof v0);
        down_from(n + 100, 100), down_fromu(n + 60, 50);
        SAY(hash(w0, sizeof w0)); SAY(hash(v0, sizeof v0)); SAY(down_sum(n + 7, 9));
    }
    SAY(same_run(f0)); SAY(same_run(f0 + 30)); SAY(same_run2(1, 1)); SAY(same_run2(1, 2));
    SAY(or8(0x11, 0x82)); or_mem(b, s, 0x40, 0x8001); SAY(hash(b, 80)); SAY(hash(s, 16)); SAY(flags(3, 9)); SAY(flags(9, 9)); SAY(or16(0x1234, 0x8001));
    SAY(calls);
    return 0;
}
