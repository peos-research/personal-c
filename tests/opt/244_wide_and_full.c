/* 128 bits with constants, rotates of bytes; bytes swapped, bit ranges, computed gotos and a switch with
 * every register taken; an absolute address. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned u32;
typedef unsigned long long u64;
typedef unsigned __int128 u128;
#define N __attribute__((noinline))

/* rotates of bytes by constants and counts */
N static u8 rolb(u8 x) { return __builtin_rotateleft8(x, 3); }
N static u8 rolbn(u8 x, u8 n) { return __builtin_rotateleft8(x, n); }

/* an absolute address: never called */
N static int absolute(int i) { return *(volatile int *)0x1230 + i; }
N static void absolute_store(int i) { *(volatile int *)0x1230 = i; }

/* 128-bit arithmetic with constants of 64 bits */
#define C1 0x9e3779b97f4a7c15ull
#define C2 0xc2b2ae3d27d4eb4full
#define C128 ((u128)C1 << 64 | C2)
N static u128 add128(u128 a) { return a + C128; }
N static u128 sub128(u128 a) { return a - C128; }
N static u128 rsub128(u128 a) { return C128 - a; }
N static u128 rsub128b(u64 h, u64 l, u128 a) { return a - ((u128)h << 64 | l); }
N static u128 twice(u128 a) { return a + a; }
N static u128 limbs(u128 a, u128 b, u128 c, u128 d, u64 x, u64 y)
{
    u128 p = a - b, q = b - c, r = c - d, s = d - a;
    p += (u128)x * y, q -= (u128)y * (u64)a, r += (u128)(u64)b * (u64)c, s -= (u128)(u64)d * x;
    p -= q, q -= r, r -= s, s -= p;
    return p ^ q * 3 ^ r * 5 ^ s * 7 ^ (a - s) ^ (b - r) ^ (c + q) ^ (d + p);
}
N static int over(int x, long y, int *r, long *q)
{
    int o = __builtin_add_overflow(x, x, r);
    o |= __builtin_add_overflow(y, y, q) << 1;
    o ^= *q > 99 ? 16 : 0;
    o |= __builtin_sub_overflow(y, (long)C1, q) << 2;
    o ^= *r > 99 ? 32 : 0;
    return o | __builtin_add_overflow(y, (long)C2, r) << 3;
}

/* the bytes swapped, stored, and bit ranges, with every register taken */
N static u64 full(u64 *p, u64 a, u64 b, u64 c, u64 d, u64 n)
{
    u64 e = a * 3, f = b * 5, g = c * 7, h = d * 9, i = a ^ d, j = b ^ c, k = a + c, l = b + d, m = a - b, o = c - d, q = a | 1, r = b | 2;
    for (u64 z = 0; z < (n & 7) + 1; z++) {
        a += e ^ z, b += f ^ a, c += g ^ b, d += h ^ c;
        e += i * a, f += j * b, g += k * c, h += l * d;
        i ^= m + e, j ^= o + f, k ^= q + g, l ^= r + h;
        m += i >> 3, o += j >> 5, q += k >> 7, r += l >> 9;
        p[0] = __builtin_bswap64(m), p[1] = __builtin_bswap64(o);
        ((u32 *)p)[4] = __builtin_bswap32((u32)q), ((u16 *)p)[10] = __builtin_bswap16((u16)r);
        p[3] = a & ((1ull << (n & 31)) - 1), p[4] = 0x123456789abcdefull & ((1ull << (n & 63)) - 1);
        p[5] = m & ((1ull << (o & 63)) - 1);
        p[6] = (u64)((u128)a * r >> 64), p[7] = (u64)((u128)m * o >> 64) ^ m * o;
        __builtin_prefetch(p + (m & 7)), __builtin_prefetch(p + (r & 7), 1), __builtin_prefetch((void *)q);
        e ^= o ? r : q, f ^= q > r ? m : o;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ i ^ j ^ k ^ l ^ m ^ o ^ q ^ r;
}

/* computed gotos, the target and the switch's value kept in the frame */
N static u64 vm(const u8 *code, u64 a, u64 b, u64 c, u64 d)
{
    static const void *const at[] = { &&add, &&mul, &&xor, &&swap, &&end };
    u64 e = a * 3, f = b * 5, g = c * 7, h = d * 9, i = a ^ d, j = b ^ c, k = a + c, l = b + d;
    const void *next = at[*code++];
    goto *next;
add: a += b ^ e, e += i, i ^= k, next = at[*code++], k += a; goto *next;
mul: b *= c | 1, f += j, j ^= l, next = at[*code++], l += b; goto *next;
xor: c ^= d + g, g += h, h ^= f, next = at[*code++], f += c; goto *next;
swap: d = __builtin_bswap64(a) + h, next = at[*code++], h -= d; goto *next;
end: return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ i ^ j ^ k ^ l;
}
N static int direct(int x)
{
    if (x > 3) goto *&&far;
    x += 5;
far:
    return x * 3;
}
N static u64 tables(const u8 *code, int n, u64 a, u64 b, u64 c, u64 d)
{
    u64 e = a * 3, f = b * 5, g = c * 7, h = d * 9, i = a ^ d, j = b ^ c, k = a + c, l = b + d;
    for (int z = 0; z < n; z++) {
        long s = code[z];
        a += e, b ^= f + a, c += g ^ b, d ^= h + c, e += i, f ^= j, g += k, h ^= l;
        i += s * a, j ^= s * b, k += s * c, l ^= s * d;
        switch (s) {
        case 0: a ^= 77; break;
        case 1: b += a >> 3; break;
        case 2: c ^= b << 2; break;
        case 3: d += c * 3; break;
        case 4: e ^= d >> 5; break;
        case 5: f += e * 11; break;
        case 6: g ^= f; break;
        case 7: h += g; break;
        }
        a += s;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h ^ i ^ j ^ k ^ l;
}
N static int eqs(double a, double b, float c, float d)
{
    int n = 0;
    for (int i = 0; i < 5; i++) {
        if (a == b) n += 3; else if (c == d) n ^= 5; else n--;
        if (c != d) n *= 3;
        a += 1, c += 0.5f;
    }
    return n;
}

int main(void)
{
    volatile int never = 0;
    u64 p[8] = { 0 };
    static const u8 code[] = { 0, 1, 2, 3, 0, 2, 1, 3, 3, 0, 1, 4 };
    static const u8 codes[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 3, 2, 1, 0 };
    if (never)
        absolute_store(absolute(2));
    for (int i = 0; i < 9; i++) printf("%d %d\n", rolb((u8)(i * 37)), rolbn((u8)(i * 41), (u8)i));
    u128 v[4] = { C128, (u128)C2 << 64 | 5, 3, ~(u128)0 };
    for (int i = 0; i < 4; i++) {
        u128 r = add128(v[i]) ^ sub128(v[i]) * 3 ^ rsub128(v[i]) * 5 ^ twice(v[i]) * 7 ^ rsub128b(C1, i, v[i]) * 9 ^ limbs(v[i], v[3 - i], v[1], v[i ^ 1], C2, i);
        int a = 0; long b = 0;
        printf("%llx %llx\n", (u64)(r >> 64), (u64)r);
        int o = over(i * 0x40000000u, (long)(i * C1), &a, &b);
        printf("%d %d %ld\n", o, a, b);
    }
    for (int i = 0; i < 70; i += 7) {
        u64 r = full(p, C1 * i, C2 ^ i, C1 + i, C2 - i, i);
        for (int k = 0; k < 8; k++) r = r * 31 + p[k];
        printf("%llx\n", r);
    }
    printf("%llx %d %d\n", vm(code, 1, 2, 3, 4), direct(1), direct(9));
    printf("%llx\n", tables(codes, sizeof codes, 1, 2, 3, 4));
    printf("%d %d %d\n", eqs(1, 2, 3, 4), eqs(1, 1, 3, 3), eqs(1, 5, 1, 2));
    return 0;
}
