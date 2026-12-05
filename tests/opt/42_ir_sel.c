/* The selector's rest (PECC-IR.md IR.12, IR.3, -fopt-irsel): the bits
   known zero (u32 casts of 64-bit shifts, masks, poly1305's carries),
   BMI2's shifts by a register and rorx, constants of .rodata loaded where
   they are read, bit set/clear/flip by an immediate (bts, btr, btc) */
#include <stdio.h>
#include <stdint.h>

typedef uint32_t u32;
typedef uint64_t u64;

/* poly1305's partial reduction */
static u32 carries(u64 x0, u64 x1, u64 x2, u64 x3, u32 x4, u32 out[5])
{
    u32 u5 = (u32)(x3 >> 32) + x4;
    u64 u0 = (u32)(u5 >> 2) * 5 + (x0 & 0xffffffff);
    u64 u1 = (u32)(u0 >> 32) + (x1 & 0xffffffff) + (x0 >> 32);
    u64 u2 = (u32)(u1 >> 32) + (x2 & 0xffffffff) + (x1 >> 32);
    u64 u3 = (u32)(u2 >> 32) + (x3 & 0xffffffff) + (x2 >> 32);
    u32 u4 = (u32)(u3 >> 32) + (u5 & 3);
    out[0] = (u32)u0, out[1] = (u32)u1, out[2] = (u32)u2, out[3] = (u32)u3, out[4] = u4;
    return u4;
}

static u64 shifts(u64 a, unsigned n, long s, u32 w)
{
    u64 r = (a << (n & 63)) ^ (a >> ((n * 7) & 63)) ^ (u64)(s >> (n & 63));
    u32 q = (w << (n & 31)) + (w >> ((n + 3) & 31));
    q ^= (w << 9 | w >> 23) + (w >> 13 | w << 19);
    r += (a << 21 | a >> 43) + q;
    r ^= (u64)(u32)(r >> 32) << 7;
    return r | (1ull << 40);
}

static const double scale[4] = { 1.5, -2.25, 1e-3, 1024.0 };

static double rodata(const double *x, int n)
{
    double s = 0;
    int i;
    for (i = 0; i < n; i++)
        s = s * scale[0] + x[i] * scale[1] + scale[2] / (x[i] + scale[3]);
    return s;
}

static u64 bits(u64 a, u32 b)
{
    a |= 1ull << 37;
    a &= ~(1ull << 3);
    a ^= 1ull << 62;
    a ^= (a & ~(u64)b) ^ ((u64)b & ~a) ^ (~a & 0xff00ff00ull);
    b ^= ~b & (b >> 3);
    b &= ~(1u << 30);
    return a + b;
}

/* byte-swapped loads and stores (IR.3, movbe) */
static u32 be32(const uint8_t *p) { return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3]; }

/* a load byte-swapped and stored at once (mp4.c's b->type = be32(h + 4)) */
struct boxt { u32 type; u64 at; };
static __attribute__((noinline)) void box(struct boxt *b, const uint8_t *h, u64 at)
{
    b->type = be32(h + 4);
    b->at = at;
}

static u64 be(const uint8_t *p, uint8_t *q, int n)
{
    u64 s = 0;
    int i;
    for (i = 0; i + 8 <= n; i += 8) {
        u32 b = be32(p + i) + (u32)i, c = be32(p + i + 4);
        s += ((u64)b << 32 | c) ^ s >> 3;
        q[i] = (uint8_t)(b >> 24), q[i + 1] = (uint8_t)(b >> 16), q[i + 2] = (uint8_t)(b >> 8), q[i + 3] = (uint8_t)b;
        q[n + i] = (uint8_t)(s >> 24), q[n + i + 1] = (uint8_t)(s >> 16), q[n + i + 2] = (uint8_t)(s >> 8), q[n + i + 3] = (uint8_t)s;
    }
    return s;
}

int main(void)
{
    u32 o[5];
    u64 h = 0;
    double x[64];
    int i;
    for (i = 0; i < 64; i++)
        x[i] = (double)(i * 37 % 101) / 7.0 - 3.0;
    for (i = 0; i < 200; i++) {
        u64 a = 0x9e3779b97f4a7c15ull * (u64)(i + 1);
        h += carries(a, a * 3, a ^ (a >> 7), a + 12345, (u32)i * 77, o);
        h ^= o[0] + o[1] + o[2] + o[3] + o[4];
        h += shifts(a, (unsigned)i, (long)(a ^ 0x8000000000000000ull) >> 3, (u32)(a >> 17));
        h = h * 31 + bits(a, (u32)a);
    }
    {
        uint8_t p[64], q[128] = { 0 };
        for (i = 0; i < 64; i++)
            p[i] = (uint8_t)(i * 29 + 7);
        h ^= be(p, q, 64);
        {
            struct boxt bx;
            box(&bx, p + 8, 99);
            h += bx.type + bx.at;
        }
        for (i = 0; i < 128; i++)
            h = h * 33 + q[i];
    }
    printf("%016llx %.9g\n", (unsigned long long)h, rodata(x, 64));
    return 0;
}
