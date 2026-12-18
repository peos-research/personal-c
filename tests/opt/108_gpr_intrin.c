/* The general-register intrinsics (x86gprintrin.h: POPCNT, LZCNT, BMI,
   BMI2, ia32intrin.h's, XSAVE, FXSR), each in a function of its own whose
   target has its extension (they run at -march=x86-64 too: code.rc), over
   the edge values (0, all ones, the top bit, an index or a start of the
   width or more, a length of 0 and of the width or more) and many random
   ones, against plain-C references here; constants (folded); arguments
   evaluated once. The checksum and the edge results are printed; the
   expected output is gcc's. x86_64 only; elsewhere the references alone. */
#include <stdio.h>
#include <string.h>

typedef unsigned long long u64;
typedef unsigned u32;
typedef unsigned short u16;
typedef unsigned char u8;

static u64 mask_w(int w) { return w == 64 ? ~0ull : (1ull << w) - 1; }

static u64 r_tz(u64 x, int w)
{
    int n = 0;
    x &= mask_w(w);
    while (n < w && !(x >> n & 1))
        n++;
    return n;
}
static u64 r_lz(u64 x, int w)
{
    int n = 0;
    x &= mask_w(w);
    while (n < w && !(x >> (w - 1 - n) & 1))
        n++;
    return n;
}
static u64 r_pop(u64 x, int w)
{
    int n = 0;
    x &= mask_w(w);
    for (; x; x >>= 1)
        n += x & 1;
    return n;
}
static u64 r_bextr(u64 x, u64 c, int w)
{
    unsigned s = c & 255, l = (c >> 8) & 255;
    u64 r;
    x &= mask_w(w);
    r = s < (unsigned)w ? x >> s : 0;
    if (l < (unsigned)w)
        r &= (1ull << l) - 1;
    return r;
}
static u64 r_bzhi(u64 x, u64 i, int w)
{
    unsigned n = i & 255;
    x &= mask_w(w);
    return n < (unsigned)w ? x & ((1ull << n) - 1) : x;
}
static u64 r_pdep(u64 x, u64 m, int w)
{
    u64 r = 0;
    int i, k = 0;
    m &= mask_w(w);
    for (i = 0; i < w; i++)
        if (m >> i & 1) {
            if (x >> k & 1)
                r |= 1ull << i;
            k++;
        }
    return r;
}
static u64 r_pext(u64 x, u64 m, int w)
{
    u64 r = 0;
    int i, k = 0;
    m &= mask_w(w);
    for (i = 0; i < w; i++)
        if (m >> i & 1) {
            if (x >> i & 1)
                r |= 1ull << k;
            k++;
        }
    return r;
}
static u64 r_rol(u64 x, int c, int w)
{
    int s = ((c % w) + w) % w;
    x &= mask_w(w);
    return s ? (x << s | x >> (w - s)) & mask_w(w) : x;
}
static u64 r_bswap(u64 x, int w)
{
    u64 r = 0;
    int i;
    for (i = 0; i < w; i += 8)
        r = r << 8 | (x >> i & 255);
    return r;
}
static u32 r_crc(u32 c, u64 v, int w)
{
    int k;
    for (k = 0; k < w; k++, v >>= 1) {
        c ^= (u32)(v & 1);
        c = c >> 1 ^ (0x82f63b78u & -(c & 1));
    }
    return c;
}
static void r_mul(u64 a, u64 b, u64 *lo, u64 *hi)
{
    u64 al = a & 0xffffffff, ah = a >> 32, bl = b & 0xffffffff, bh = b >> 32;
    u64 ll = al * bl, lh = al * bh, hl = ah * bl, hh = ah * bh;
    u64 mid = (ll >> 32) + (lh & 0xffffffff) + (hl & 0xffffffff);
    *lo = (ll & 0xffffffff) | mid << 32;
    *hi = hh + (lh >> 32) + (hl >> 32) + (mid >> 32);
}

#if defined __x86_64__
#include <x86intrin.h>
#include <mm_malloc.h>
#define T(e) __attribute__((noinline, target(e)))
#define N __attribute__((noinline))
T("popcnt") static int i_pop32(u32 x) { return _mm_popcnt_u32(x); }
T("popcnt") static long long i_pop64(u64 x) { return _mm_popcnt_u64(x); }
T("lzcnt") static u32 i_lz32(u32 x) { return _lzcnt_u32(x); }
T("lzcnt") static u64 i_lz64(u64 x) { return _lzcnt_u64(x); }
T("lzcnt") static u16 i_lz16(u16 x) { return __lzcnt16(x); }
T("bmi") static u32 i_tz32(u32 x) { return _tzcnt_u32(x); }
T("bmi") static u64 i_tz64(u64 x) { return _tzcnt_u64(x); }
T("bmi") static u16 i_tz16(u16 x) { return _tzcnt_u16(x); }
T("bmi") static u32 i_andn32(u32 x, u32 y) { return _andn_u32(x, y); }
T("bmi") static u64 i_andn64(u64 x, u64 y) { return __andn_u64(x, y); }
T("bmi") static u32 i_bextr32(u32 x, u32 s, u32 l) { return _bextr_u32(x, s, l); }
T("bmi") static u64 i_bextr64(u64 x, u32 s, u32 l) { return _bextr_u64(x, s, l); }
T("bmi") static u32 i_bextrc32(u32 x, u32 c) { return __bextr_u32(x, c); }
T("bmi") static u64 i_bextrc64(u64 x, u64 c) { return __bextr_u64(x, c); }
T("bmi") static u32 i_blsi32(u32 x) { return _blsi_u32(x); }
T("bmi") static u64 i_blsi64(u64 x) { return _blsi_u64(x); }
T("bmi") static u32 i_blsmsk32(u32 x) { return _blsmsk_u32(x); }
T("bmi") static u64 i_blsmsk64(u64 x) { return _blsmsk_u64(x); }
T("bmi") static u32 i_blsr32(u32 x) { return _blsr_u32(x); }
T("bmi") static u64 i_blsr64(u64 x) { return _blsr_u64(x); }
T("bmi2") static u32 i_bzhi32(u32 x, u32 i) { return _bzhi_u32(x, i); }
T("bmi2") static u64 i_bzhi64(u64 x, u32 i) { return _bzhi_u64(x, i); }
T("bmi2") static u32 i_pdep32(u32 x, u32 m) { return _pdep_u32(x, m); }
T("bmi2") static u64 i_pdep64(u64 x, u64 m) { return _pdep_u64(x, m); }
T("bmi2") static u32 i_pext32(u32 x, u32 m) { return _pext_u32(x, m); }
T("bmi2") static u64 i_pext64(u64 x, u64 m) { return _pext_u64(x, m); }
T("bmi2") static u64 i_mulx64(u64 a, u64 b, u64 *hi) { return _mulx_u64(a, b, hi); }
#if defined __PECC__
/* (gcc has _mulx_u32 only for 32-bit x86) */
T("bmi2") static u32 i_mulx32(u32 a, u32 b, u32 *hi) { return _mulx_u32(a, b, hi); }
#else
T("bmi2") static u32 i_mulx32(u32 a, u32 b, u32 *hi) { u64 p = (u64)a * b; *hi = p >> 32; return (u32)p; }
#endif
N static u8 i_rolb(u8 x, int c) { return __rolb(x, c); }
N static u16 i_rolw(u16 x, int c) { return __rolw(x, c); }
N static u32 i_rold(u32 x, int c) { return __rold(x, c); }
N static u64 i_rolq(u64 x, int c) { return __rolq(x, c); }
N static u8 i_rorb(u8 x, int c) { return __rorb(x, c); }
N static u16 i_rorw(u16 x, int c) { return __rorw(x, c); }
N static u32 i_rord(u32 x, int c) { return __rord(x, c); }
N static u64 i_rorq(u64 x, int c) { return __rorq(x, c); }
N static u32 i_rol5(u32 x) { return _rotl(x, 5); }
N static u64 i_lror7(u64 x) { return _lrotr(x, 7); }
N static u16 i_rotwl3(u16 x) { return _rotwl(x, 3); }
N static int i_bsfd(int x) { return __bsfd(x); }
N static int i_bsrd(int x) { return __bsrd(x); }
N static int i_bsfq(long long x) { return __bsfq(x); }
N static int i_bsrq(long long x) { return __bsrq(x); }
N static int i_bswapd(int x) { return _bswap(x); }
N static long long i_bswapq(long long x) { return _bswap64(x); }
N static int i_popcntd(u32 x) { return _popcnt32(x); }
N static int i_popcntq(u64 x) { return _popcnt64(x); }
T("crc32") static u32 i_crcb(u32 c, u8 v) { return __crc32b(c, v); }
T("crc32") static u32 i_crcw(u32 c, u16 v) { return __crc32w(c, v); }
T("crc32") static u32 i_crcd(u32 c, u32 v) { return __crc32d(c, v); }
T("crc32") static u64 i_crcq(u64 c, u64 v) { return __crc32q(c, v); }
N static int i_tsc(void)
{
    unsigned aux;
    u64 a = __rdtsc(), b = __rdtscp(&aux);
    return b >= a;
}
N static u64 i_flags(void) { u64 f = __readeflags(); __writeeflags(f); __pause(); return __readeflags() & 0x2; }
T("xsave") static u64 i_xcr0(void) { return _xgetbv(0) & 1; }
static unsigned char xbuf[4096] __attribute__((aligned(64)));
T("xsave") static int i_xsave(void)
{
    memset(xbuf, 0, sizeof xbuf);
    _xsave(xbuf, 1);
    _xrstor(xbuf, 1);
    _xsave64(xbuf, 1);
    _xrstor64(xbuf, 1);
    return xbuf[0] | xbuf[1] << 8; /* FCW */
}
N static int i_fxsave(void)
{
    memset(xbuf, 0, 512);
    _fxsave(xbuf);
    _fxrstor(xbuf);
    _fxsave64(xbuf);
    _fxrstor64(xbuf);
    return xbuf[0] | xbuf[1] << 8;
}
/* compiled, not run (privileged) */
T("xsave") __attribute__((used)) static void i_priv(u64 v) { _xsetbv(0, v); (void)_rdpmc(0); }
/* an argument with a side effect: evaluated once */
T("bmi,bmi2,lzcnt") static u64 i_once(u64 *p)
{
    u64 r = _blsr_u64(*p++);
    r += _bzhi_u64(*p++, 9) + _lzcnt_u64(*p++) + _pdep_u64(*p++, 0xff00) + _bextr_u64(*p++, 4, 4);
    return r + (u64)(*p);
}
T("bmi,bmi2,lzcnt,popcnt") static u64 i_const(void)
{
    return _tzcnt_u32(0) + _lzcnt_u64(0) + _bzhi_u32(0xffffffff, 77) + _pdep_u64(0x5, 0xf0f0)
         + _pext_u32(0xf0f0, 0xff00) + _bextr_u64(~0ull, 60, 200) + _andn_u64(1, 3) + _blsmsk_u32(0)
         + __rolb(0x81, 1) + __rorq(1, 1) + _mm_popcnt_u64(~0ull);
}
#endif

static u64 hash = 1469598103934665603ull;
static int bad;
static void mix(u64 v) { hash = (hash ^ v) * 1099511628211ull; }
static void eq(const char *what, u64 got, u64 want, u64 x, u64 y)
{
    mix(want);
    if (got != want && bad++ < 10)
        printf("bad %s(%llx, %llx): %llx, not %llx\n", what, x, y, got, want);
}

static u64 rs = 0x9e3779b97f4a7c15ull;
static u64 rnd(void)
{
    rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17;
    /* (sparse and dense bits, small values) */
    switch (rs >> 61) {
    case 0: return rs & 0xff;
    case 1: return rs & (rs >> 7) & (rs >> 13);
    case 2: return rs | (rs >> 5);
    case 3: return 1ull << (rs & 63);
    default: return rs;
    }
}

static void one(u64 x, u64 y, int c)
{
#if defined __x86_64__
#define I(e) (e)
#else
#define I(e) want
#endif
    u64 want, lo, hi;
    u32 h32;
    want = r_pop(x, 32); eq("pop32", I((u64)i_pop32((u32)x)), want, x, 0);
    want = r_pop(x, 64); eq("pop64", I((u64)i_pop64(x)), want, x, 0);
    want = r_lz(x, 32); eq("lz32", I(i_lz32((u32)x)), want, x, 0);
    want = r_lz(x, 64); eq("lz64", I(i_lz64(x)), want, x, 0);
    want = r_lz(x, 16); eq("lz16", I(i_lz16((u16)x)), want, x, 0);
    want = r_tz(x, 32); eq("tz32", I(i_tz32((u32)x)), want, x, 0);
    want = r_tz(x, 64); eq("tz64", I(i_tz64(x)), want, x, 0);
    want = r_tz(x, 16); eq("tz16", I(i_tz16((u16)x)), want, x, 0);
    want = ~x & y & 0xffffffff; eq("andn32", I(i_andn32((u32)x, (u32)y)), want, x, y);
    want = ~x & y; eq("andn64", I(i_andn64(x, y)), want, x, y);
    want = r_bextr(x, (c & 255) | (y & 255) << 8, 32); eq("bextr32", I(i_bextr32((u32)x, (u32)c, (u32)y)), want, x, y);
    want = r_bextr(x, (c & 255) | (y & 255) << 8, 64); eq("bextr64", I(i_bextr64(x, (u32)c, (u32)y)), want, x, y);
    want = r_bextr(x, y, 32); eq("bextrc32", I(i_bextrc32((u32)x, (u32)y)), want, x, y);
    want = r_bextr(x, y, 64); eq("bextrc64", I(i_bextrc64(x, y)), want, x, y);
    want = x & -x & 0xffffffff; eq("blsi32", I(i_blsi32((u32)x)), want, x, 0);
    want = x & -x; eq("blsi64", I(i_blsi64(x)), want, x, 0);
    want = (x ^ (x - 1)) & 0xffffffff;
    if (!(u32)x)
        want = 0xffffffff;
    eq("blsmsk32", I(i_blsmsk32((u32)x)), want, x, 0);
    want = x ^ (x - 1); eq("blsmsk64", I(i_blsmsk64(x)), want, x, 0);
    want = x & (x - 1) & 0xffffffff; eq("blsr32", I(i_blsr32((u32)x)), want, x, 0);
    want = x & (x - 1); eq("blsr64", I(i_blsr64(x)), want, x, 0);
    want = r_bzhi(x, (u32)c, 32); eq("bzhi32", I(i_bzhi32((u32)x, (u32)c)), want, x, c);
    want = r_bzhi(x, (u32)c, 64); eq("bzhi64", I(i_bzhi64(x, (u32)c)), want, x, c);
    want = r_pdep(x, y, 32); eq("pdep32", I(i_pdep32((u32)x, (u32)y)), want, x, y);
    want = r_pdep(x, y, 64); eq("pdep64", I(i_pdep64(x, y)), want, x, y);
    want = r_pext(x, y, 32); eq("pext32", I(i_pext32((u32)x, (u32)y)), want, x, y);
    want = r_pext(x, y, 64); eq("pext64", I(i_pext64(x, y)), want, x, y);
    r_mul(x, y, &lo, &hi);
#if defined __x86_64__
    {
        u64 h;
        eq("mulx64", i_mulx64(x, y, &h), lo, x, y);
        eq("mulx64hi", h, hi, x, y);
    }
#else
    eq("mulx64", lo, lo, x, y);
    eq("mulx64hi", hi, hi, x, y);
#endif
    r_mul(x & 0xffffffff, y & 0xffffffff, &lo, &hi);
    want = lo & 0xffffffff; eq("mulx32", I(i_mulx32((u32)x, (u32)y, &h32)), want, x, y);
#if defined __x86_64__
    eq("mulx32hi", h32, lo >> 32, x, y);
#else
    eq("mulx32hi", lo >> 32, lo >> 32, x, y);
#endif
    want = r_rol(x, c, 8); eq("rolb", I(i_rolb((u8)x, c)), want, x, c);
    want = r_rol(x, c, 16); eq("rolw", I(i_rolw((u16)x, c)), want, x, c);
    want = r_rol(x, c, 32); eq("rold", I(i_rold((u32)x, c)), want, x, c);
    want = r_rol(x, c, 64); eq("rolq", I(i_rolq(x, c)), want, x, c);
    want = r_rol(x, -c, 8); eq("rorb", I(i_rorb((u8)x, c)), want, x, c);
    want = r_rol(x, -c, 16); eq("rorw", I(i_rorw((u16)x, c)), want, x, c);
    want = r_rol(x, -c, 32); eq("rord", I(i_rord((u32)x, c)), want, x, c);
    want = r_rol(x, -c, 64); eq("rorq", I(i_rorq(x, c)), want, x, c);
    want = r_rol(x, 5, 32); eq("rotl5", I(i_rol5((u32)x)), want, x, 0);
    want = r_rol(x, -7, 64); eq("lrotr7", I(i_lror7(x)), want, x, 0);
    want = r_rol(x, 3, 16); eq("rotwl3", I(i_rotwl3((u16)x)), want, x, 0);
    if ((u32)x) {
        want = r_tz(x, 32); eq("bsfd", I((u64)i_bsfd((int)x)), want, x, 0);
        want = 31 - r_lz(x, 32); eq("bsrd", I((u64)i_bsrd((int)x)), want, x, 0);
    }
    if (x) {
        want = r_tz(x, 64); eq("bsfq", I((u64)i_bsfq((long long)x)), want, x, 0);
        want = 63 - r_lz(x, 64); eq("bsrq", I((u64)i_bsrq((long long)x)), want, x, 0);
    }
    want = r_bswap(x, 32); eq("bswapd", I((u64)(u32)i_bswapd((int)x)), want, x, 0);
    want = r_bswap(x, 64); eq("bswapq", I((u64)i_bswapq((long long)x)), want, x, 0);
    want = r_pop(x, 32); eq("popcntd", I((u64)i_popcntd((u32)x)), want, x, 0);
    want = r_pop(x, 64); eq("popcntq", I((u64)i_popcntq(x)), want, x, 0);
    want = r_crc((u32)y, x & 255, 8); eq("crcb", I(i_crcb((u32)y, (u8)x)), want, x, y);
    want = r_crc((u32)y, x & 0xffff, 16); eq("crcw", I(i_crcw((u32)y, (u16)x)), want, x, y);
    want = r_crc((u32)y, x & 0xffffffff, 32); eq("crcd", I(i_crcd((u32)y, (u32)x)), want, x, y);
    want = r_crc((u32)y, x, 64); eq("crcq", I(i_crcq(y, x)), want, x, y);
#undef I
}

int main(void)
{
    static const u64 edge[] = { 0, 1, 2, 3, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0xffff, 0x10000,
                                0x7fffffff, 0x80000000, 0xffffffff, 0x100000000ull, 0x8000000000000000ull,
                                0x7fffffffffffffffull, ~0ull, 0xfffffffffffffffeull, 0x5555555555555555ull,
                                0xaaaaaaaaaaaaaaaaull, 0x0123456789abcdefull, 0xf0f0f0f00f0f0f0full };
    static const int idx[] = { 0, 1, 7, 8, 15, 16, 31, 32, 33, 63, 64, 65, 127, 128, 200, 255, 256, 257,
                               300, 0x1020, 0x2008, 0x4020, 0x0820, 0xff00, 0xffff, -1, -8, -31, -64 };
    int i, j, k, n = sizeof edge / sizeof *edge, m = sizeof idx / sizeof *idx;
    for (i = 0; i < n; i++)
        for (j = 0; j < n; j++)
            one(edge[i], edge[j], idx[(i + j) % m]);
    for (i = 0; i < n; i++)
        for (k = 0; k < m; k++) {
            one(edge[i], (u64)(long long)idx[k], idx[k]);
            one(edge[i], edge[(i + k) % n], idx[k]);
        }
    for (i = 0; i < 3000; i++) {
        u64 x = rnd(), y = rnd();
        one(x, y, (int)(rnd() & 511) - 128);
    }
    printf("checked hash %016llx bad %d\n", hash, bad);
    /* the edges, printed (gcc's) */
#if defined __x86_64__
    printf("tz %u %llu %u lz %u %llu %u\n", i_tz32(0), i_tz64(0), i_tz16(0), i_lz32(0), i_lz64(0), i_lz16(0));
    printf("bzhi %x %x %x %llx %llx %llx\n", i_bzhi32(~0u, 0), i_bzhi32(~0u, 32), i_bzhi32(~0u, 0x120),
           i_bzhi64(~0ull, 63), i_bzhi64(~0ull, 64), i_bzhi64(~0ull, 255));
    printf("bextr %x %x %x %llx %llx %llx\n", i_bextr32(~0u, 32, 8), i_bextr32(0x12345678, 4, 0),
           i_bextr32(0x12345678, 4, 200), i_bextr64(~0ull, 64, 8), i_bextr64(~0ull, 1, 64),
           i_bextrc64(0x8000000000000000ull, 0x013f));
    printf("bls %x %x %x %llx %llx %llx\n", i_blsi32(0), i_blsmsk32(0), i_blsr32(0), i_blsi64(0), i_blsmsk64(0),
           i_blsr64(0));
    printf("pdep %llx pext %llx\n", i_pdep64(~0ull, ~0ull), i_pext64(~0ull, 0x8000000000000001ull));
    {
        u64 h;
        u32 h32;
        u64 l = i_mulx64(~0ull, ~0ull, &h);
        u32 l32 = i_mulx32(~0u, ~0u, &h32);
        printf("mulx %llx %llx %x %x\n", l, h, l32, h32);
    }
    printf("rot %x %x %x %llx\n", i_rolb(0x81, 9), i_rorw(0x8001, -1), i_rold(1, 32), i_rorq(1, 65));
    {
        u64 v[6] = { 12, 0xffff, 1, 3, 0x1234, 99 };
        printf("once %llu\n", i_once(v));
    }
    printf("const %llu\n", i_const());
    printf("sys %d %llu %llu %x %x\n", i_tsc(), i_flags(), i_xcr0(), i_xsave(), i_fxsave());
    {
        /* mm_malloc.h: aligned, writable, freed */
        static const unsigned al[] = { 1, 2, 8, 16, 32, 64, 4096 };
        unsigned k, ok = 0;
        for (k = 0; k < sizeof al / sizeof *al; k++) {
            char *p = _mm_malloc(100 + k, al[k]);
            ok += p && !((unsigned long)p & (al[k] - 1));
            if (p)
                memset(p, k, 100 + k), _mm_free(p);
        }
        printf("mm %u %d\n", ok, _mm_malloc(8, 24) == 0);
    }
#else
    printf("tz 32 64 16 lz 32 64 16\n");
    printf("bzhi 0 ffffffff ffffffff 7fffffffffffffff ffffffffffffffff ffffffffffffffff\n");
    printf("bextr 0 0 1234567 0 7fffffffffffffff 1\n");
    printf("bls 0 ffffffff 0 0 ffffffffffffffff 0\n");
    printf("pdep ffffffffffffffff pext 3\n");
    printf("mulx 1 fffffffffffffffe 1 fffffffe\n");
    printf("rot 3 3 1 8000000000000000\n");
    printf("once 1452\n");
    printf("const 9223372045444710898\n");
    printf("sys 1 2 1 37f 37f\n");
    printf("mm 7 1\n");
#endif
    return 0;
}
