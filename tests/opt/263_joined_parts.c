/* The parts of one value stored apart and read whole; constants known only after a branch or a loop is gone; a product
 * of an affine value with a power of two in it; a function whose end is reached without a value (nobody reads it). */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
#ifdef __BMI__
#include <immintrin.h>
#define ANDN(a, b) _andn_u32(a, b)
#else
#define ANDN(a, b) (~(a) & (b))
#endif
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
#define N __attribute__((noinline))
N static u32 late1(u32 x) { u32 k; if (x > 3) k = 5; else { k = 5; x += 9; } return ANDN(k, x) + 3; }
N static u32 late2(u32 x) { u32 k = 1; for (int i = 0; i < 3; i++) k += 2; return ANDN(k, x) + 3; }
N static u32 late3(u32 x, u32 k) { return ANDN(k, x) + 3; }
static int shown;
N static void thing(int x) { shown += x; __asm__ volatile(""); }
N static long long some3(int x) { if (x > 2) return x * 3ll; thing(x); }
N static u64 products(u64 n, u64 m, u64 k) { u64 s = 0; for (u64 i = 0; i < n; i++) { u64 j = i * m; s ^= (j + 5) * k; s += s >> 7; } return s; }
N static u64 products2(u64 n, u64 k) { u64 m, s = 0; if (n > 4) m = 8; else { m = 8; k += 2; } for (u64 i = 0; i < n; i++) { u64 j = i * m; s ^= (j + 5) * k; s += s >> 7; } return s; }
struct four { u32 a; u16 c, d; };
struct pair { u32 a, b; };
N static u64 whole(u64 x) { struct four t; t.a = x, t.c = x >> 32, t.d = x >> 48; struct four u = t; u64 r; memcpy(&r, &u, 8); return r * 3; }
N static u64 whole2(u64 x) { struct pair t; t.a = x, t.b = x >> 32; struct pair u = t; u64 r; memcpy(&r, &u, 8); return r * 3; }
N static u64 whole3(u64 x) { struct pair t; memcpy(&t, &x, 8); t.a += 0; struct pair u = t; u.b ^= 0; u64 r; memcpy(&r, &u, 8); return r * 3; }
N static u64 whole4(u64 x) { union { u64 q; struct pair p; struct four f; } t, u; t.q = x; u.p.a = t.p.a; u.p.b = t.q >> 32; return u.q * 3; }
N static u64 whole5(u64 x) { struct pair t; u64 hi = x >> 32, q = (hi << 32) | (u32)x, r; memcpy(&t, &q, 8); u32 s = t.a ^ t.b; memcpy(&r, &t, 8); return r * 3 + s; }
N static u64 whole6(u64 x) { struct four t; u64 hi = x >> 48, mid = (u16)(x >> 32), q = (hi << 48) | (mid << 32) | (u32)x, r; memcpy(&t, &q, 8); u32 s = t.a ^ t.c ^ t.d; memcpy(&r, &t, 8); return r * 3 + s; }
N static u64 whole7(u64 x) { struct pair t; u64 hi = x >> 32, q = (hi << 32) | (x & 1), r; memcpy(&t, &q, 8); t.a = (u32)x; memcpy(&r, &t, 8); return r * 3; }
N static u64 whole8(u64 x) { struct pair t, u; u64 hi = x >> 32, q = (hi << 32) | (x & 1), r; memcpy(&t, &q, 8); t.a = (u32)x; u = t; u32 s = u.a ^ u.b; memcpy(&r, &u, 8); return r * 3 + s; }
N static int place(int x)
{
    static const void *const at[] = { &&a, &&b, &&c };
    const void *p = at[1];
    int k = 0;
a:  x = x * 3 + 1;
    goto *p;
c:  return x + 2;
b:  if (++k < 5) goto a;
    return x;
}
N static int place2(int x)
{
    static const void *const at[] = { &&a, &&b, &&c };
    int k = 0;
a:  x = x * 3 + 1;
    thing(x);
    goto *at[1];
c:  return x + 2;
b:  thing(k); if (++k < 5) goto *at[1];
    return x;
}
union both { u64 q; struct pair p; struct four f; };
N static u64 whole9(u64 x) { union both t; t.p.a = (u32)x; t.p.b = (u32)(x >> 32 ^ 0x80000000u); return t.q * 3; }
N static u64 whole10(u64 x) { union both t; t.f.a = (u32)x; t.f.c = (u16)(x >> 32), t.f.d = (u16)(x >> 48 ^ 0x8000u); return t.q * 3; }
N static u64 whole11(u64 x) { union both t; t.p.a = (int)(x >> 3), t.p.b = (int)(x >> 35); return t.q + 1; }
N static u64 whole12(u64 x) { union both t; t.p.a = (u32)(x >> 40), t.p.b = (u32)(x >> 40 >> 32); return t.q + 1; }
N static u32 whole13(u64 x) { union { u32 w; struct { u16 a, b; } h; } t; t.h.a = (u16)(x >> 24), t.h.b = (u16)(x >> 40); return t.w * 5; }
int main(void)
{
    for (int i = 0; i < 9; i++) {
        u64 x = 0x123456789abcdef1ull * (u64)(i * i + 1);
        printf("%u %u %u ", late1(i), late2(i), late3(i, 5));
        printf("%lld ", i > 2 ? some3(i) : 4);
        printf("%llx %llx ", (unsigned long long)products(i, 8, x), (unsigned long long)products2(i, x));
        printf("%llx %llx %llx %llx ", (unsigned long long)whole7(x), (unsigned long long)whole8(x), (unsigned long long)whole9(x), (unsigned long long)whole10(x));
        printf("%llx %llx %x ", (unsigned long long)whole11(x), (unsigned long long)whole12(x), whole13(x));
        printf("%llx %llx ", (unsigned long long)whole5(x), (unsigned long long)whole6(x));
        printf("%llx %llx %llx %llx\n", (unsigned long long)whole(x), (unsigned long long)whole2(x), (unsigned long long)whole3(x), (unsigned long long)whole4(x));
    }
    some3(1);
    printf("%d\n", shown);
    return 0;
}
