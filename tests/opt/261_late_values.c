/* Values that calls make one after the other and that are used after all of them: those past the registers a call
 * keeps are in the frame, and read from there by a byte swap, a choice, a prefetch, a switch, a 64-bit or. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
#define N __attribute__((noinline))
static u64 seed = 12345;
N static u64 get(void) { seed = seed * 6364136223846793005ull + 1442695040888963407ull; return seed >> 7; }
N static u64 fold(u64 a, u64 b, u64 c, u64 d) { return a + b * 3 + c * 5 + d * 7; }
static u8 bytes[4096];

struct out { u16 a[8]; u32 b[8]; u64 c[8]; };
N static void swaps16(struct out *o)
{
    u16 a = (u16)get(), b = (u16)get(), c = (u16)get(), d = (u16)get(), e = (u16)get(), f = (u16)get(), g = (u16)get(), h = (u16)get();
    get();
    o->a[0] = __builtin_bswap16(a), o->a[1] = __builtin_bswap16(b), o->a[2] = __builtin_bswap16(c), o->a[3] = __builtin_bswap16(d);
    o->a[4] = __builtin_bswap16(e), o->a[5] = __builtin_bswap16(f), o->a[6] = __builtin_bswap16(g), o->a[7] = __builtin_bswap16(h);
}
N static void swaps32(struct out *o)
{
    u32 a = (u32)get(), b = (u32)get(), c = (u32)get(), d = (u32)get(), e = (u32)get(), f = (u32)get(), g = (u32)get(), h = (u32)get();
    get();
    o->b[0] = __builtin_bswap32(a), o->b[1] = __builtin_bswap32(b), o->b[2] = __builtin_bswap32(c), o->b[3] = __builtin_bswap32(d);
    o->b[4] = __builtin_bswap32(e), o->b[5] = __builtin_bswap32(f), o->b[6] = __builtin_bswap32(g), o->b[7] = __builtin_bswap32(h);
}
N static void swaps64(struct out *o)
{
    u64 a = get(), b = get(), c = get(), d = get(), e = get(), f = get(), g = get(), h = get();
    get();
    o->c[0] = __builtin_bswap64(a), o->c[1] = __builtin_bswap64(b), o->c[2] = __builtin_bswap64(c), o->c[3] = __builtin_bswap64(d);
    o->c[4] = __builtin_bswap64(e), o->c[5] = __builtin_bswap64(f), o->c[6] = __builtin_bswap64(g), o->c[7] = __builtin_bswap64(h);
}
N static u64 choose(u64 x, u64 y)
{
    u64 k = get(), l = get(), m = get();
    int a = k < l, b = get() > x, c = (get() & 3) == 1, d = get() != k, e = (get() & 7) < 5, f = get() < y, g = (get() & 1) == 0, h = m > l;
    get();
    u64 s = a ? x : y, t = b ? y : x + 1, u = c ? x + 3 : y, v = d ? y + 5 : x, w = e ? x : y + 9, z = f ? y : x + 11, q = g ? x + 13 : y, r = h ? y + 15 : x;
    return s ^ t * 3 ^ u * 5 ^ v * 7 ^ w * 9 ^ z * 11 ^ q * 13 ^ r * 15;
}
/* the condition itself, not its opposite */
N static u64 choose3(u64 x, u64 y)
{
    int a = (get() & 3) < 2, b = (get() & 7) > 3, c = (get() & 3) == 1, d = (get() & 15) != 7, e = (get() & 7) < 5, f = (get() & 63) > 30, g = (get() & 1) == 0, h = (get() & 31) > 7;
    u64 z = get();
    u64 s = !a ? x : z, t = !b ? z : x, u = !c ? x : y, v = !d ? y : z, w = !e ? z : y, p = !f ? y : x, q = !g ? x : z, r = !h ? y : z;
    get();
    if (!a) s += t;
    if (!b) t = r;
    if (!c) u = q;
    if (!d) v = p;
    if (!e) w = s;
    return s ^ t * 3 ^ u * 5 ^ v * 7 ^ w * 9 ^ p * 11 ^ q * 13 ^ r * 15 ^ (u64)(a + b * 2 + c * 4 + d * 8 + e * 16 + f * 32 + g * 64 + h * 128);
}
/* one address prefetched before and after calls */
N static u64 fetches3(const u8 *a, u64 i, u64 j)
{
    const u8 *b = a + i * 4 + 3, *c = a + j * 2 + 5, *d = a + i + j, *e = a + i * 8 + 1, *f = a + j * 4 + 9, *g = a + 77;
    __builtin_prefetch(b), __builtin_prefetch(c), __builtin_prefetch(d), __builtin_prefetch(e), __builtin_prefetch(f), __builtin_prefetch(g), __builtin_prefetch(a);
    u64 s = get();
    __builtin_prefetch(b, 1), __builtin_prefetch(c, 1), __builtin_prefetch(d, 1), __builtin_prefetch(e, 1), __builtin_prefetch(f, 1), __builtin_prefetch(g, 1), __builtin_prefetch(a, 1);
    s += get();
    __builtin_prefetch(b, 0, 1), __builtin_prefetch(c, 0, 1), __builtin_prefetch(d, 0, 1), __builtin_prefetch(e, 0, 1), __builtin_prefetch(f, 0, 1), __builtin_prefetch(g, 0, 1), __builtin_prefetch(a, 0, 1);
    return s + *b + *c * 3 + *d * 5 + *e * 7 + *f * 9 + *g * 11 + *a;
}
/* a dozen addresses with nothing between: every register has one */
N static u64 fetches4(const u8 *const *p)
{
    const u8 *a = p[0], *b = p[1], *c = p[2], *d = p[3], *e = p[4], *f = p[5], *g = p[6], *h = p[7], *i = p[8], *j = p[9], *k = p[10], *l = p[11];
    __builtin_prefetch(a), __builtin_prefetch(b), __builtin_prefetch(c), __builtin_prefetch(d), __builtin_prefetch(e), __builtin_prefetch(f);
    __builtin_prefetch(g), __builtin_prefetch(h), __builtin_prefetch(i), __builtin_prefetch(j), __builtin_prefetch(k), __builtin_prefetch(l);
    u64 s = 0;
    for (int z = 0; z < 4; z++) s = s * 3 + a[z] + b[z] * 3 + c[z] * 5 + d[z] * 7 + e[z] * 9 + f[z] * 11 + g[z] * 13 + h[z] * 15 + i[z] * 17 + j[z] * 19 + k[z] * 21 + l[z];
    return s;
}
/* a switch of a dozen calls, its value from before the last call */
N static u64 late_switch3(void)
{
    u64 a = get(), b = get(), c = get(), d = get(), e = get(), f = get(), op = get() & 15, g = get();
    a += get();
    switch (op) {
    case 0: a ^= get(); break;
    case 1: b += get(); break;
    case 2: c ^= get(); break;
    case 3: d += get() * 3; break;
    case 4: e ^= get() >> 3; break;
    case 5: f += get(); break;
    case 6: g ^= get(); break;
    case 7: a += get() + 5; break;
    case 8: b ^= get() + 9; break;
    case 9: c += get() * 5; break;
    case 10: d ^= get() * 7; break;
    case 11: e += get(); break;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ op;
}
N static u64 choose2(void)
{
    _Bool a = get() & 1, b = get() & 2, c = get() & 4, d = get() & 8, e = get() & 16, f = get() & 32, g = get() & 64;
    u64 p = get(), q = get(), r = get();
    u64 s = a ? p : q, t = b ? q : r, u = c ? r : p, v = d ? p : r, w = e ? r : q, x = f ? q : p, y = g ? p + 1 : q;
    return s ^ t * 3 ^ u * 5 ^ v * 7 ^ w * 9 ^ x * 11 ^ y * 13;
}
N static u64 fetches(void)
{
    const u8 *a = bytes + (get() & 1023), *b = bytes + (get() & 1023), *c = bytes + (get() & 1023), *d = bytes + (get() & 1023), *e = bytes + (get() & 1023),
             *f = bytes + (get() & 1023), *g = bytes + (get() & 1023), *h = bytes + (get() & 1023);
    u64 s = get();
    __builtin_prefetch(a), __builtin_prefetch(b, 1), __builtin_prefetch(c, 0, 0), __builtin_prefetch(d, 0, 1), __builtin_prefetch(e, 0, 2);
    __builtin_prefetch(f), __builtin_prefetch(g), __builtin_prefetch(h);
    s += get();
    return s + *a + *b * 3 + *c * 5 + *d * 7 + *e * 9 + *f * 11 + *g * 13 + *h * 15;
}
N static u64 fetches2(int n)
{
    const u8 *a = bytes, *b = bytes + 1, *c = bytes + 2, *d = bytes + 3, *e = bytes + 4, *f = bytes + 5;
    u64 s = 0;
    for (int i = 0; i < n; i++) {
        __builtin_prefetch(a), __builtin_prefetch(b), __builtin_prefetch(c), __builtin_prefetch(d), __builtin_prefetch(e), __builtin_prefetch(f);
        u64 k = get();
        a += k & 7, b += k >> 3 & 7, c += k >> 6 & 7, d += k >> 9 & 7, e += k >> 12 & 7, f += k >> 15 & 7;
        s += *a ^ *b ^ *c ^ *d ^ *e ^ *f;
    }
    return s;
}
/* a switch of a value from before the calls */
N static u64 late_switch(void)
{
    u64 a = get(), b = get(), c = get(), d = get(), e = get(), f = get(), op = get() & 15, g = get();
    get();
    a ^= b, b += c, c ^= d, d += e, e ^= f, f += g, g ^= a;
    switch (op) {
    case 0: a ^= 5; break;
    case 1: b += 7; break;
    case 2: c ^= 9; break;
    case 3: d += e; break;
    case 4: e ^= f >> 3; break;
    case 5: f += 13; break;
    case 6: g ^= a; break;
    case 7: a += 17; break;
    case 8: b ^= c; break;
    case 9: c += 3; break;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ op;
}
N static u64 late_switch2(int n)
{
    u64 s = 0, ops[8];
    for (int k = 0; k < 8; k++) ops[k] = get() & 15;
    u64 a = ops[0], b = ops[1], c = ops[2], d = ops[3], e = ops[4], f = ops[5], g = ops[6], h = ops[7];
    for (int i = 0; i < n; i++) {
        u64 op = (a + i) & 15;
        u64 r = get();
        s += r ^ b, b += get(), c ^= b, d += c, e ^= d, f += e, g ^= f, h += g, a = h & 15;
        switch (op) {
        case 3: a ^= 5; break;
        case 4: b += 7; break;
        case 5: c ^= 9; break;
        case 6: d += e; break;
        case 7: e ^= f >> 3; break;
        case 8: f += 13; break;
        case 9: g ^= a; break;
        case 10: h += 17; break;
        case 11: s ^= h; break;
        }
        s += op;
    }
    return a ^ b * 3 ^ c * 5 ^ d * 7 ^ e * 9 ^ f * 11 ^ g * 13 ^ h * 15 ^ s;
}
/* operations with a constant too wide for the instruction, the result a fourth argument */
#define WIDE 0x123456789abcdef0ull
N static u64 wide(u64 x, u64 y) { return fold(1, 2, 3, x | WIDE) + fold(1, 2, 3, y & WIDE) * 3 + fold(1, 2, 3, x ^ WIDE) * 5 + fold(1, 2, 3, y + WIDE) * 7 + fold(1, 2, 3, x * WIDE) * 9 + fold(1, 2, 3, WIDE - y) * 11; }
/* a constant's low bits, counted by what is where the result goes */
N static u32 one(u32 x) { return x + 1; }
N static u32 low(u32 n) { u32 k = n & 31; return one(0x9abcdef1u & ((1u << k) - 1)); }
N static u64 low2(u64 n, u64 m) { n &= 63; return one(0x5678 & (u32)((1ull << n) - 1)) + m; }

int main(void)
{
    struct out o;
    memset(&o, 0, sizeof o);
    for (int i = 0; i < 4096; i++) bytes[i] = (u8)(i * 7 ^ i >> 3);
    for (int i = 0; i < 40; i++) {
        swaps16(&o), swaps32(&o), swaps64(&o);
        u64 h = 1;
        for (size_t k = 0; k < sizeof o; k++) h = h * 0x100000001b3ull ^ ((u8 *)&o)[k];
        printf("%llx", (unsigned long long)h);
        printf(" %llx", (unsigned long long)choose(i, i * 77));
        printf(" %llx", (unsigned long long)choose2());
        printf(" %llx", (unsigned long long)choose3(i, i * 77));
        printf(" %llx", (unsigned long long)fetches3(bytes, i, i * 3));
        const u8 *at[12];
        for (int k = 0; k < 12; k++) at[k] = bytes + i * k + k;
        printf(" %llx", (unsigned long long)fetches4(at));
        printf(" %llx", (unsigned long long)late_switch3());
        printf(" %llx", (unsigned long long)fetches());
        printf(" %llx", (unsigned long long)fetches2(i));
        printf(" %llx", (unsigned long long)late_switch());
        printf(" %llx", (unsigned long long)late_switch2(i));
        printf(" %llx %x %llx\n", (unsigned long long)wide(i, i * 5), low(i), (unsigned long long)low2(i, i));
    }
    return 0;
}
