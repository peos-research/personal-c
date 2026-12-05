/* A quotient and a remainder of the same operands are one division (the
   lifter makes both of a div instruction; the lowering made each with a
   division of its own, the one nothing read too): the quotient alone, the
   remainder alone, both in either order, signed and unsigned, 32 and 64
   bits, results that cross a call, that are returned, stored, or land where
   an operand was, in loops, and pairs that are not one (other operands,
   another width, another sign). The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>

typedef unsigned long long u64;
typedef long long i64;
typedef unsigned u32;

#define NI __attribute__((noinline)) static

NI u32 q32(u32 a, u32 n) { return a / n; }
NI u32 r32(u32 a, u32 n) { return a % n; }
NI u64 q64(u64 a, u64 n) { return a / n; }
NI u64 r64(u64 a, u64 n) { return a % n; }
NI int sq32(int a, int n) { return a / n; }
NI int sr32(int a, int n) { return a % n; }
NI i64 sq64(i64 a, i64 n) { return a / n; }
NI i64 sr64(i64 a, i64 n) { return a % n; }

NI u32 both32(u32 a, u32 n, u32 *r) { *r = a % n; return a / n; }
NI u32 both32r(u32 a, u32 n, u32 *q) { *q = a / n; return a % n; }
NI int sboth32(int a, int n, int *r) { int q = a / n; *r = a % n; return q; }
NI i64 sboth64(i64 a, i64 n) { i64 q = a / n, r = a % n; return (i64)((u64)q * 1000 + (u64)r); }
NI u64 both64(u64 a, u64 n) { u64 r = a % n, q = a / n; return (q << 20) ^ r; }
/* the operands read again after both */
NI u64 after(u64 a, u64 n) { u64 q = a / n, r = a % n; return q + r + a + n; }
/* q * n + r is a */
NI int back(int a, int n) { return (a / n) * n + a % n == a; }
/* not pairs */
NI u64 swapped(u64 a, u64 n) { return a / n + n % (a | 1); }
NI u64 widths(u64 a, u64 n) { return a / n + (u32)a % (u32)(n | 1); }
NI i64 signs(i64 a, i64 n) { return a / n + (i64)((u64)a % (u64)n); }
NI u64 twice(u64 a, u64 n) { return a / n + a / n + a % n + a % n; }

NI u64 mix(u64 x) { return x * 0x9e3779b97f4a7c15ull + 12345; }
/* the results across a call */
NI u64 across(u64 a, u64 n) { u64 q = a / n, r = a % n; u64 m = mix(a); return q ^ r ^ m; }
NI u64 across1(u64 a, u64 n) { u64 r = a % n; u64 m = mix(n); return (a / n) + r + m; }

/* digits in a base that is a variable */
NI int digits(u64 v, u32 base, char *out)
{
    char t[72];
    int n = 0, k = 0;
    do {
        u64 d = v % base;
        v /= base;
        t[n++] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    } while (v);
    while (n)
        out[k++] = t[--n];
    out[k] = 0;
    return k;
}
NI i64 gcd(i64 a, i64 b) { while (b) { i64 t = a % b; a = b; b = t; } return a; }
/* a sum of quotients and one of remainders over a loop */
NI u64 sums(const u32 *p, int n, u32 d, u64 *rs)
{
    u64 q = 0, r = 0;
    for (int i = 0; i < n; i++) {
        q += p[i] / d;
        r += p[i] % d;
    }
    *rs = r;
    return q;
}
/* only the remainder read in one arm, only the quotient in the other */
NI u32 arms(u32 a, u32 n, int c) { u32 q = a / n, r = a % n; return c ? q : r; }
/* the remainder tested, the quotient made in a block after it */
NI u64 guard(u64 a, u64 n) { if (a % n) return 1 + mix(a); return a / n; }
NI int sguard(int a, int n, int *o) { int r = a % n; if (r < 0) { *o = r; return -1; } *o = a / n; return r; }
struct qr { i64 q, r; };
NI struct qr pair(i64 a, i64 n) { struct qr x = { a / n, a % n }; return x; }

int main(void)
{
    static const u64 as[] = { 0, 1, 7, 100, 12345678901234567ull, 0xffffffffull, 0x100000000ull, ~0ull, 0x8000000000000000ull };
    static const u64 ns[] = { 1, 2, 3, 7, 10, 255, 65536, 0xfffffffful, 0x123456789abcull, ~0ull };
    u64 h = 0;
    for (unsigned i = 0; i < sizeof as / sizeof as[0]; i++)
        for (unsigned j = 0; j < sizeof ns / sizeof ns[0]; j++) {
            u64 a = as[i], n = ns[j];
            u32 a3 = (u32)a, n3 = (u32)n ? (u32)n : 5, t = 0;
            int sa = (int)a3, sn = (int)n3, st = 0;
            i64 la = (i64)a, ln = (i64)n;
            if (sa == -2147483647 - 1 && sn == -1)
                sa++;
            if (la == (i64)0x8000000000000000ull && ln == -1)
                la++;
            h = mix(h ^ q32(a3, n3)), h = mix(h ^ r32(a3, n3)), h = mix(h ^ q64(a, n)), h = mix(h ^ r64(a, n));
            h = mix(h ^ (u64)sq32(sa, sn)), h = mix(h ^ (u64)sr32(sa, sn));
            h = mix(h ^ (u64)sq64(la, ln)), h = mix(h ^ (u64)sr64(la, ln));
            h = mix(h ^ both32(a3, n3, &t)), h = mix(h ^ t), h = mix(h ^ both32r(a3, n3, &t)), h = mix(h ^ t);
            h = mix(h ^ (u64)sboth32(sa, sn, &st)), h = mix(h ^ (u64)st);
            h = mix(h ^ (u64)sboth64(la, ln)), h = mix(h ^ both64(a, n)), h = mix(h ^ after(a, n));
            h = mix(h ^ (u64)back(sa, sn)), h = mix(h ^ swapped(a, n)), h = mix(h ^ widths(a, n));
            h = mix(h ^ (u64)signs(la, ln)), h = mix(h ^ twice(a, n)), h = mix(h ^ across(a, n)), h = mix(h ^ across1(a, n));
            h = mix(h ^ arms(a3, n3, 0)), h = mix(h ^ arms(a3, n3, 1));
            h = mix(h ^ guard(a, n)), h = mix(h ^ (u64)sguard(sa, sn, &st)), h = mix(h ^ (u64)st);
            {
                struct qr x = pair(la, ln);
                h = mix(h ^ (u64)x.q), h = mix(h ^ (u64)x.r);
            }
        }
    printf("hash %llx\n", h);
    {
        char s[72];
        u32 d[6] = { 100, 7, 0xffffffffu, 12345, 1, 999999 };
        u64 r;
        printf("%d %s", digits(12345678901234567ull, 10, s), s);
        printf(" %d %s", digits(~0ull, 16, s), s);
        printf(" %d %s", digits(0, 2, s), s);
        printf(" %d %s\n", digits(255, 2, s), s);
        printf("%lld %lld %lld\n", gcd(1071, 462), gcd(-48, 18), gcd(1000000007, 998244353));
        printf("%llu", sums(d, 6, 7, &r));
        printf(" %llu\n", r);
        printf("%d %d %d %d\n", sq32(-17, 5), sr32(-17, 5), sq32(17, -5), sr32(17, -5));
        printf("%lld %u %u\n", sboth64(-12345, 100), arms(1000, 33, 0), arms(1000, 33, 1));
    }
    return 0;
}
