/* Loops of pointers and loops counting down made loops of a counter from
   0 by 1 for the vectorizer (x86_64-ir.c xv_ivcanon, -fopt-irvector), and
   unsigned comparisons in vector loops (xv_cmp): walks to an end pointer
   by < and by !=, while (n--), for (; n > 0; n--), steps of 1, 2, 4 and
   8 bytes, two pointers and a third read, an invariant stored, unsigned
   clamps and counts; lengths across the vector loop's rounds and tail and
   0; loops left as they are (a pointer read after the loop, one stepping
   down, one read as a value) give the same results */
#include <stdio.h>
#include <stdint.h>

static uint32_t a32[300], b32[300], c32[300];
static uint16_t a16[300], b16[300];
static uint8_t a8[300], b8[300];
static uint64_t a64[300], b64[300];

static void add1(uint32_t *d, const uint32_t *s, int n)
{
    uint32_t *e = d + n;
    while (d < e)
        *d++ = *s++ + 1;
}

static void fill(uint32_t *d, uint32_t v, int n)
{
    while (n--)
        *d++ = v;
}

static void mix16(uint16_t *d, const uint16_t *s, const uint16_t *t, long n)
{
    for (; n > 0; n--)
        *d++ = (uint16_t)(*s++ ^ *t++);
}

static void neq8(uint8_t *d, const uint8_t *s, const uint8_t *e)
{
    for (; s != e; s++, d++)
        *d = (uint8_t)(*s + 3);
}

static uint64_t sum64(const uint64_t *p, unsigned n)
{
    uint64_t t = 0;
    while (n--)
        t += *p++ * 3;
    return t;
}

static void clampu(uint32_t *d, const uint32_t *s, uint32_t lim, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[i] > lim ? lim : s[i];
}

static uint32_t countu(const uint32_t *s, uint32_t lim, int n)
{
    uint32_t k = 0;
    for (int i = 0; i < n; i++)
        k += s[i] >= lim;
    return k;
}

static void minu64(uint64_t *d, const uint64_t *s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = d[i] < s[i] ? d[i] : s[i];
}

/* left as they are */
static uint32_t *upto(uint32_t *d, uint32_t v, int n)
{
    while (n--)
        *d++ = v;
    return d;
}

static void down(uint32_t *d, int n)
{
    uint32_t *p = d + n;
    while (p > d) {
        p--;
        *p = *p * 2 + 1;
    }
}

static uint64_t addrs(const uint32_t *p, int n)
{
    uint64_t t = 0;
    const uint32_t *b = p;
    while (n--)
        t += (uint64_t)(p++ - b) * *p;
    return t;
}

static uint64_t hash32(const uint32_t *p, int n)
{
    uint64_t h = 1469598103934665603ull;
    for (int i = 0; i < n; i++)
        h = (h ^ p[i]) * 1099511628211ull;
    return h;
}

int main(void)
{
    uint64_t x = 88172645463325252ull, all = 0;
    for (int n = 0; n < 70; n += n < 40 ? 1 : 7) {
        for (int i = 0; i < 300; i++) {
            x ^= x << 13, x ^= x >> 7, x ^= x << 17;
            a32[i] = b32[i] = c32[i] = (uint32_t)x;
            a16[i] = b16[i] = (uint16_t)(x >> 32);
            a8[i] = b8[i] = (uint8_t)(x >> 48);
            a64[i] = b64[i] = x;
        }
        add1(a32 + 1, b32 + 3, n);
        fill(c32 + 2, (uint32_t)n * 77u, n);
        mix16(a16 + 1, b16, b16 + 5, n);
        neq8(a8 + 3, b8 + 1, b8 + 1 + n);
        all = all * 31 + sum64(b64 + 2, (unsigned)n);
        clampu(b32 + 100, a32, 0x80000000u + (uint32_t)n * 1000u, n);
        all = all * 31 + countu(a32, 0x7ffffff0u, n);
        minu64(a64 + 4, b64 + 9, n);
        all = all * 31 + (uint64_t)(upto(c32 + 200, 5, n) - c32);
        down(b32 + 250, n < 40 ? n : 40);
        all = all * 31 + addrs(a32, n);
        all = all * 31 + hash32(a32, 300) + hash32(b32, 300) + hash32(c32, 300);
        for (int i = 0; i < 300; i++)
            all = all * 31 + a16[i] + a8[i] * 7u + (a64[i] >> 7);
    }
    printf("%016llx\n", (unsigned long long)all);
    return 0;
}
