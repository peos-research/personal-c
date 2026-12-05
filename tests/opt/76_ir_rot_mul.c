/* Rotations by a variable count ((x >> n) | (x << -n) in its forms, 32 and
   64 bits, a count of 0 and of the width or more), rotations by a constant
   into another register (rorx), the 128-bit product of two 64-bit values
   (one mulx; the high half alone), the carry of a sum (s < a: setb after
   the add, adc where it is added), a multiply-accumulate over limbs, and
   floating selects that are minss, maxss, minsd, maxsd with NaN, -0 and
   +0. The expected output is gcc's. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef unsigned long long u64;
typedef unsigned u32;
typedef unsigned __int128 u128;

__attribute__((noinline)) static u64 rorv(u64 x, unsigned n) { return (x >> (n & 63)) | (x << ((-n) & 63)); }
__attribute__((noinline)) static u64 rolv(u64 x, unsigned n) { return (x << (n & 63)) | (x >> ((64 - n) & 63)); }
__attribute__((noinline)) static u32 rorv32(u32 x, unsigned n) { return (x >> (n & 31)) | (x << ((-n) & 31)); }
__attribute__((noinline)) static u32 rolv32(u32 x, unsigned n) { return (x << (n & 31)) | (x >> (32 - (n & 31)) % 32); }
__attribute__((noinline)) static u64 ror_range(u64 x, unsigned n) { return n ? (x >> n) | (x << (64 - n)) : x; }
__attribute__((noinline)) static u64 rorx(u64 x) { return (x >> 13) | (x << 51); }
__attribute__((noinline)) static u32 rorx32(u32 x, u32 *o) { *o = x; return (x << 7) | (x >> 25); }
/* not a rotation: + and ^ of the two shifts, different values */
__attribute__((noinline)) static u64 notrot(u64 x, u64 y, unsigned n) { return ((x >> (n & 63)) | (y << ((-n) & 63))) + ((x >> (n & 63)) ^ (x << ((-n) & 63))); }

__attribute__((noinline)) static u64 mulhi(u64 a, u64 b) { return (u64)(((u128)a * b) >> 64); }
__attribute__((noinline)) static u128 mul128(u64 a, u64 b) { return (u128)a * b; }
__attribute__((noinline)) static u64 mulboth(u64 a, u64 b, u64 *lo) { u128 p = (u128)a * b; *lo = (u64)p; return (u64)(p >> 64); }
__attribute__((noinline)) static u64 mulconst(u64 a) { u128 p = (u128)a * 0x9e3779b97f4a7c15ull; return (u64)p ^ (u64)(p >> 64); }

__attribute__((noinline)) static u64 addc(u64 a, u64 b, u64 *c) { u64 s = a + b; *c = s < a; return s; }
__attribute__((noinline)) static u32 addc32(u32 a, u32 b, u32 *c) { u32 s = a + b; *c = s < b; return s; }
__attribute__((noinline)) static int carry_branch(u64 a, u64 b) { u64 s = a + b; if (s < a) return 7; return (int)(s & 3); }
__attribute__((noinline)) static u64 add2(u64 a0, u64 a1, u64 b0, u64 b1, u64 *hi)
{
    u64 lo = a0 + b0, c = lo < a0;
    *hi = a1 + b1 + c;
    return lo;
}
__attribute__((noinline)) static void mac(u64 *r, const u64 *a, u64 b, int n)
{
    u64 c = 0;
    for (int i = 0; i < n; i++) {
        u128 t = (u128)a[i] * b + r[i] + c;
        r[i] = (u64)t;
        c = (u64)(t >> 64);
    }
    r[n] = c;
}
__attribute__((noinline)) static u128 add128(u128 a, u128 b) { return a + b; }

__attribute__((noinline)) static float fmin1(float a, float b) { return a < b ? a : b; }
__attribute__((noinline)) static float fmax1(float a, float b) { return a > b ? a : b; }
__attribute__((noinline)) static float fmin2(float a, float b) { return b > a ? a : b; }
__attribute__((noinline)) static float fmax2(float a, float b) { return b < a ? a : b; }
__attribute__((noinline)) static float fle(float a, float b) { return a <= b ? a : b; }
__attribute__((noinline)) static float fge(float a, float b) { return a >= b ? a : b; }
__attribute__((noinline)) static double dmin1(double a, double b) { return a < b ? a : b; }
__attribute__((noinline)) static double dmax1(double a, double b) { return a > b ? a : b; }
__attribute__((noinline)) static double dle(double a, double b) { return a <= b ? b : a; }
__attribute__((noinline)) static double dclamp(double x, double lo, double hi) { x = x < lo ? lo : x; return x > hi ? hi : x; }
__attribute__((noinline)) static double dmin_mem(const double *p) { return p[0] < p[1] ? p[0] : p[1]; }

static void pf(double d)
{
    u64 bits;
    memcpy(&bits, &d, 8);
    printf(" %llx", bits);
}

int main(void)
{
    static const u64 xs[] = { 0, 1, 0x8000000000000001ull, 0x123456789abcdef0ull, 0xffffffffffffffffull, 0xfedcba9876543210ull };
    u64 h = 0, o;
    u32 o32;
    unsigned i, n;
    for (i = 0; i < sizeof xs / sizeof xs[0]; i++) {
        for (n = 0; n < 130; n++) {
            h = h * 31 + rorv(xs[i], n) + rolv(xs[i], n) * 3 + rorv32((u32)xs[i], n) + rolv32((u32)(xs[i] >> 7), n)
                + notrot(xs[i], xs[(i + 1) % 6], n);
            if (n < 64)
                h += ror_range(xs[i], n);
        }
        h = h * 31 + rorx(xs[i]) + rorx32((u32)xs[i], &o32) + o32;
    }
    printf("rot %llx\n", h);
    h = 0;
    for (i = 0; i < 6; i++)
        for (n = 0; n < 6; n++) {
            u128 p = mul128(xs[i], xs[n]);
            u64 c;
            h = h * 31 + mulhi(xs[i], xs[n]) + (u64)p + (u64)(p >> 64) + mulboth(xs[i], xs[n], &o) + o + mulconst(xs[i]);
            h = h * 31 + addc(xs[i], xs[n], &c) + c + carry_branch(xs[i], xs[n]);
            h = h * 31 + addc32((u32)xs[i], (u32)xs[n], &o32) + o32;
            h = h * 31 + add2(xs[i], xs[n], xs[n], xs[i], &c) + c;
            p = add128(((u128)xs[i] << 64) | xs[n], ((u128)xs[n] << 64) | xs[i]);
            h = h * 31 + (u64)p + (u64)(p >> 64);
        }
    printf("mul %llx\n", h);
    {
        u64 r[9] = { 1, 2, 3, ~0ull, ~0ull, 5, 0, ~0ull, 0 }, a[8] = { ~0ull, ~0ull, 7, ~0ull, 0, 9, ~0ull, ~1ull };
        mac(r, a, ~0ull, 8);
        mac(r, a, 0x123456789ull, 8);
        for (i = 0; i < 9; i++)
            printf(" %llx", r[i]);
        printf("\n");
    }
    {
        volatile double zero = 0.0;
        double nan = zero / zero, v[] = { 1.5, -2.0, 0.0, -0.0, 1e300, -1e-300 };
        double all[8];
        int a, b;
        for (a = 0; a < 6; a++)
            all[a] = v[a];
        all[6] = nan, all[7] = -nan;
        for (a = 0; a < 8; a++) {
            for (b = 0; b < 8; b++) {
                float x = (float)all[a], y = (float)all[b];
                double p[2] = { all[a], all[b] };
                pf(fmin1(x, y)), pf(fmax1(x, y)), pf(fmin2(x, y)), pf(fmax2(x, y)), pf(fle(x, y)), pf(fge(x, y));
                pf(dmin1(all[a], all[b])), pf(dmax1(all[a], all[b])), pf(dle(all[a], all[b]));
                pf(dclamp(all[a], -1.0, all[b])), pf(dmin_mem(p));
            }
            printf("\n");
        }
    }
    return 0;
}
