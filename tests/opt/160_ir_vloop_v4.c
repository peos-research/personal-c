/* The loops of x86-64-v4 (x86_64-vloop.c): lanes of 512 bits, the last
   rounds under a mask, conditions as masks, elements kept side by side.
   Each loop runs with counts 0 to 140 and some more, its arrays ending
   where a mapping ends (the page after it may not be touched) and the
   bytes around what it stores looked at too; a checksum of each. The same
   at every level: the results are C's. */
#define _GNU_SOURCE
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

typedef int8_t i8; typedef uint8_t u8; typedef int16_t i16; typedef uint16_t u16;
typedef int32_t i32; typedef uint32_t u32; typedef int64_t i64; typedef uint64_t u64;
#define NI __attribute__((noinline)) static u64
#define R restrict
/* a map, a reduction */
#define M(nm, D, A, B, E) NI nm(void *R d_, const void *R a_, const void *R b_, long n) \
    { D *R d = d_; const A *R a = a_; const B *R b = b_; (void)a; (void)b; for (long i = 0; i < n; i++) E; return 0; }
#define S(nm, T, A, B, I, E) NI nm(void *R d_, const void *R a_, const void *R b_, long n) \
    { const A *R a = a_; const B *R b = b_; T s = I; (void)a; (void)b; (void)d_; for (long i = 0; i < n; i++) E; return (u64)s; }
/* kept elements: how many */
#define C(nm, D, A, B, T, E) NI nm(void *R d_, const void *R a_, const void *R b_, long n) \
    { D *R d = d_; const A *R a = a_; const B *R b = b_; T k = 0; (void)a; (void)b; for (long i = 0; i < n; i++) E; return (u64)k; }

M(add8, u8, u8, u8, d[i] = a[i] + b[i])
M(mul64, i64, i64, i64, d[i] = (u64)a[i] * b[i])
M(max64, i64, i64, i64, d[i] = a[i] > b[i] ? a[i] : b[i])
M(umin64, u64, u64, u64, d[i] = a[i] < b[i] ? a[i] : b[i])
M(sar64, i64, i64, i64, d[i] = a[i] >> 5)
M(abs64, i64, i64, i64, d[i] = a[i] < 0 ? 0 - (u64)a[i] : a[i])
M(shlv16, u16, u16, u16, d[i] = a[i] << (b[i] & 15))
M(shrv64, u64, u64, u64, d[i] = a[i] >> (b[i] & 63))
M(rotl32, u32, u32, u32, d[i] = (a[i] << 7 | a[i] >> 25) + b[i])
M(rotv32, u32, u32, u32, d[i] = a[i] << (b[i] & 31) | a[i] >> (-b[i] & 31))
M(u32tof, float, u32, u32, d[i] = (float)a[i])
M(u64tod, double, u64, u64, d[i] = (double)a[i])
M(u64tof, float, u64, u64, d[i] = (float)a[i])
M(i64tof, float, i64, i64, d[i] = (float)a[i])
M(ftoi64, i64, float, float, d[i] = (i64)a[i])
M(dtou64, u64, double, double, d[i] = (u64)(a[i] < 0 ? -a[i] : a[i]))
M(ultsel, u32, u32, u32, d[i] = a[i] < b[i] ? a[i] * 3 : b[i])
M(clamp8, u8, i32, i32, d[i] = a[i] < 0 ? 0 : a[i] > 255 ? 255 : a[i])
M(avg8, u8, u8, u8, d[i] = (a[i] + b[i] + 1) >> 1)
M(tern32, u32, u32, u32, d[i] = (a[i] & b[i]) | (~a[i] & d[i]))
M(cst8, u8, u8, u8, if (a[i] > b[i]) d[i] = a[i])
M(cst16, i16, i16, i16, if (a[i] > b[i]) d[i] = a[i])
M(ifelse, i32, i32, i32, if (a[i] > b[i]) d[i] = (u32)a[i] - b[i]; else d[i] = (u32)b[i] * 3)
M(ifelse2, i32, i32, i32, if (a[i] > 0) { d[i] = a[i] ^ b[i]; } else if (b[i] > 0) d[i] = b[i])
M(ifdiv, double, double, double, if (b[i] != 0) d[i] = a[i] / b[i]; else d[i] = 0)
M(pop32, u32, u32, u32, d[i] = __builtin_popcount(a[i]))
M(lz32, u32, u32, u32, d[i] = a[i] ? __builtin_clz(a[i]) : 32)
M(bswap16, u16, u16, u16, d[i] = __builtin_bswap16(a[i]))
M(stride2, i32, i32, i32, d[i] = a[2 * i])
M(rgba, u8, u8, u8, d[i] = (a[4 * i] * 77 + a[4 * i + 1] * 150 + a[4 * i + 2] * 29) >> 8)
M(revif, i32, i32, i32, if (b[i] > 0) d[i] = a[n - 1 - i])
M(revif2, u64, u64, u8, { if (b[i] != 3) d[n - 1 - i] = a[i]; if (a[i] > 5) d[n - 1 - i] ^= b[i]; })
M(divc, u32, u32, u32, d[i] = a[i] / 10)
M(sdivc, i32, i32, i32, d[i] = a[i] / 7)
M(iota, i32, i32, i32, d[i] = (i32)(i * 3))
M(addidx, i32, i32, i32, d[i] = (u32)d[i] + (u32)i)
M(cntback, u16, u8, i16, { long j = n - 1 - i; if (300 >= b[2 * j + 1]) d[j] = 255 - a[i]; else d[j] = 100; })
/* (pairs of 32 bits: two registers a round) */
M(pairsum, u32, u32, u32, d[i] = a[2 * i] + a[2 * i + 1])
M(pairpick, i32, i32, i32, if (a[2 * i + 1] > b[i]) d[i] = a[2 * i] ^ b[i])
M(pairflt, float, float, float, d[i] = a[2 * i] * b[i] - a[2 * i + 1])
S(pairin, u64, i32, i32, 0, s += a[2 * i] < 20 && a[2 * i + 1] < 20 && a[2 * i] > -20)
S(pairlow, u32, u64, u32, 5, s += ((u32)a[i] >> 6 | b[i - 2]) * (u32)a[i])
S(pairacc, u32, u32, u32, 7, if (a[2 * i + 1] >= 9) s += a[2 * i] * 3)
S(sum32to64, i64, i32, i32, 0, s += a[i])
S(sum8to64, u64, u8, u8, 0, s += a[i])
S(xor8, u8, u8, u8, 0, s ^= a[i])
S(dot8, u32, u8, i8, 0, s += a[i] * b[i])
S(dot16, u32, i16, i16, 0, s += (u32)(a[i] * b[i]))
S(sad8, u32, u8, u8, 0, s += a[i] > b[i] ? a[i] - b[i] : b[i] - a[i])
S(count8, u32, u8, u8, 0, s += a[i] == 10)
S(csum32, u32, i32, i32, 0, if (a[i] > 0) s += a[i])
S(umax64, u64, u64, u64, 5, s = a[i] > s ? a[i] : s)
S(min8, u8, u8, u8, 255, s = a[i] < s ? a[i] : s)
S(maxs8, u32, i8, i8, 3, { u32 x = (u32)a[i]; s = x > s ? x : s; })
S(prod32, u32, u32, u32, 1, s *= a[i])
C(keep32, i32, i32, i32, long, if (a[i] > b[i]) d[k++] = a[i])
C(keep64, i64, i64, i64, long, if (a[i] > b[i]) d[k++] = a[i])
C(keep8, u8, u8, u8, size_t, if (a[i] != 32) d[k++] = a[i])
C(keep16, i16, i16, i16, int, if (a[i] != 0) d[k++] = b[i])
C(keepix, i32, i32, i32, long, if (a[i] > b[i]) d[k++] = i)
C(keepflt, float, float, float, long, if (a[i] <= b[i]) d[k++] = a[i] * 2)
C(keepin, i32, i32, i32, long, if (d[i] & 1) d[k++] = d[i])

NI keepptr(void *R d_, const void *R a_, const void *R b_, long n)
{
    i32 *p = d_;
    const i32 *a = a_, *b = b_;
    for (long i = 0; i < n; i++)
        if (a[i] < b[i])
            *p++ = a[i] ^ 1;
    return (u64)(p - (i32 *)d_);
}

/* (a count and a sum of elements read downwards) */
NI cntrev(void *R d_, const void *R a_, const void *R b_, long n)
{
    const u16 *R a = a_;
    const u32 *R b = b_;
    u32 s = 1;
    u64 m = 0;
    (void)d_;
    for (long i = 0; i < n; i++) {
        if ((u32)a[n - 1 - i] >= (a[n - 1 - i] == 32 ? b[n - 1 - i] : (u32)a[n - 1 - i]))
            m++;
        else
            s += b[n - 1 - i];
    }
    return m * 1000003 + s;
}

/* (the arrays the same: not in lanes, or as if not) */
NI overlap(void *d_, const void *a_, const void *b_, long n)
{
    u32 *d = d_;
    const u32 *a = d + n / 3;
    long i, e = n - n / 3;
    (void)a_;
    for (i = 0; i < e; i++)
        d[i] = a[i] * 3 + ((const u32 *)b_)[i];
    for (i = 0; i < e; i++)
        d[i + n / 3] = d[i] + 1;
    return 0;
}

static unsigned char *mp[3];
static u64 x = 88172645463325252ull, h;
static u64 rnd(void) { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; }

/* n elements of sz bytes up to the end of mapping i, noise before them */
static void *put(int i, long n, int sz, int fl)
{
    unsigned char *e = mp[i] + 8192;
    for (long j = 1; j <= n + 80 / sz; j++) {
        u64 v = rnd(), w = rnd() % 4;
        double g = (double)((int)(v % 65536) - 32768) / 16;
        float f = (float)g;
        v = w == 0 ? v % 9 - 4 : w == 1 ? (v & 1 ? 32 : 10) : v;
        memcpy(e - j * sz, fl ? sz == 4 ? (void *)&f : (void *)&g : (void *)&v, sz);
    }
    return e - n * sz;
}

/* (a sum of bytes beside 32- and 64-bit lanes: 8, 4 or 2 bytes a round) */
NI bytes4(void *R d_, const void *R a_, const void *R b_, long n)
{
    const u8 *R a = a_;
    const u32 *R b = b_;
    u32 s = 1, t = 0;
    (void)d_;
    for (long i = 0; i < n; i++)
        s += (a[i] >= 64 ? a[i] : 100) & 100, t ^= b[i] * 5;
    return (u64)s << 32 | t;
}
NI bytes8(void *R d_, const void *R a_, const void *R b_, long n)
{
    const u8 *R a = a_;
    const double *R b = b_;
    double *R d = d_;
    u32 s = 1;
    for (long i = 0; i < n; i++)
        s += (a[i] >= 64 ? a[i] : 100) & 100, d[i] = b[i] / 3;
    return s;
}

/* (two loops, the second from where the first ends: the constant 16 is one
   value, made in the first's header) */
static __attribute__((noinline)) void wordsof(u32 *w, u32 n) { for (u32 i = 0; i < n; i++) h = (h ^ w[i]) * 0x100000001b3ull; }
NI schedule(void *R d_, const void *R a_, const void *R b_, long n)
{
    const u8 *p = b_;
    u32 w[64];
    (void)d_, (void)a_;
    if (n < 64)
        return 0;
    for (int i = 0; i < 16; i++)
        w[i] = (u32)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++)
        w[i] = w[i - 16] + (w[i - 15] >> 3 ^ w[i - 15] << 25) + (w[i - 2] >> 10 ^ w[i - 2] << 13);
    wordsof(w, 64);
    return w[63];
}

typedef u64 fn(void *R, const void *R, const void *R, long);
#define F(nm, D, A, B, mul, mb) { #nm, nm, sizeof(D), sizeof(A), sizeof(B), (D)0.5 != 0, (A)0.5 != 0, (B)0.5 != 0, mul, mb }
static const struct { const char *n; fn *f; int sd, sa, sb, fd, fa, fb, mul, mb; } t[] = {
    F(add8, u8, u8, u8, 1, 1), F(mul64, i64, i64, i64, 1, 1), F(max64, i64, i64, i64, 1, 1), F(umin64, u64, u64, u64, 1, 1),
    F(sar64, i64, i64, i64, 1, 1), F(abs64, i64, i64, i64, 1, 1), F(shlv16, u16, u16, u16, 1, 1), F(shrv64, u64, u64, u64, 1, 1),
    F(rotl32, u32, u32, u32, 1, 1), F(rotv32, u32, u32, u32, 1, 1), F(u32tof, float, u32, u32, 1, 1), F(u64tod, double, u64, u64, 1, 1),
    F(u64tof, float, u64, u64, 1, 1), F(i64tof, float, i64, i64, 1, 1), F(ftoi64, i64, float, float, 1, 1), F(dtou64, u64, double, double, 1, 1),
    F(ultsel, u32, u32, u32, 1, 1), F(clamp8, u8, i32, i32, 1, 1), F(avg8, u8, u8, u8, 1, 1), F(tern32, u32, u32, u32, 1, 1),
    F(cst8, u8, u8, u8, 1, 1), F(cst16, i16, i16, i16, 1, 1), F(ifelse, i32, i32, i32, 1, 1), F(ifelse2, i32, i32, i32, 1, 1),
    F(ifdiv, double, double, double, 1, 1), F(pop32, u32, u32, u32, 1, 1), F(lz32, u32, u32, u32, 1, 1), F(bswap16, u16, u16, u16, 1, 1),
    F(stride2, i32, i32, i32, 2, 1), F(rgba, u8, u8, u8, 4, 1), F(revif, i32, i32, i32, 1, 1), F(revif2, u64, u64, u8, 1, 1),
    F(pairsum, u32, u32, u32, 2, 1), F(pairpick, i32, i32, i32, 2, 1), F(pairflt, float, float, float, 2, 1),
    F(pairin, u64, i32, i32, 2, 1), F(pairlow, u32, u64, u32, 1, 1), F(pairacc, u32, u32, u32, 2, 1),
    F(divc, u32, u32, u32, 1, 1), F(sdivc, i32, i32, i32, 1, 1), F(iota, i32, i32, i32, 1, 1), F(addidx, i32, i32, i32, 1, 1),
    F(cntback, u16, u8, i16, 1, 2), F(sum32to64, i64, i32, i32, 1, 1), F(sum8to64, u64, u8, u8, 1, 1), F(xor8, u8, u8, u8, 1, 1),
    F(dot8, u32, u8, i8, 1, 1), F(dot16, u32, i16, i16, 1, 1), F(sad8, u32, u8, u8, 1, 1), F(count8, u32, u8, u8, 1, 1),
    F(csum32, u32, i32, i32, 1, 1), F(umax64, u64, u64, u64, 1, 1), F(min8, u8, u8, u8, 1, 1), F(maxs8, u32, i8, i8, 1, 1),
    F(prod32, u32, u32, u32, 1, 1), F(keep32, i32, i32, i32, 1, 1), F(keep64, i64, i64, i64, 1, 1), F(keep8, u8, u8, u8, 1, 1),
    F(keep16, i16, i16, i16, 1, 1), F(keepix, i32, i32, i32, 1, 1), F(keepflt, float, float, float, 1, 1), F(keepin, i32, i32, i32, 1, 1),
    F(keepptr, i32, i32, i32, 1, 1), F(cntrev, u32, u16, u32, 1, 1), F(bytes4, u8, u8, u32, 1, 1), F(bytes8, double, u8, double, 1, 1), F(schedule, u8, u8, u8, 1, 1), F(overlap, u32, u32, u32, 1, 1),
};

int main(void)
{
    static const int more[] = { 191, 192, 193, 255, 256, 257, 300 };
    for (int i = 0; i < 3; i++) {
        mp[i] = mmap(0, 8192 + 4096, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (mp[i] == MAP_FAILED || mprotect(mp[i] + 8192, 4096, PROT_NONE))
            return 1;
    }
    for (unsigned k = 0; k < sizeof t / sizeof *t; k++) {
        h = 0;
        for (int j = 0; j < 148; j++) {
            long n = j < 141 ? j : more[j - 141];
            void *d = put(0, n, t[k].sd, t[k].fd);
            /* (the last element read is the mapping's last) */
            void *a = put(1, n ? t[k].mul * n : 0, t[k].sa, t[k].fa), *b = put(2, t[k].mb * n, t[k].sb, t[k].fb);
            u64 r = t[k].f(d, a, b, n), v;
            h = (h ^ r) * 0x100000001b3ull;
            for (int i = 0; i < 2560; i += 8) {
                memcpy(&v, mp[0] + 8192 - 2560 + i, 8);
                h = (h ^ v ^ h >> 29) * 0x100000001b3ull;
            }
        }
        printf("%s %016llx\n", t[k].n, (unsigned long long)h);
    }
    return 0;
}
