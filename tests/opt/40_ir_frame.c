/* The frame the IR leaves (PECC-IR.md IR.17, xl_frame_compact): locals
   made values around arrays that stay memory, an array indexed with a
   constant folded into the displacement (SHA-256's w[i - 2], w[i - 15]),
   an object whose address is passed on, objects next to each other and
   sibling blocks' locals, a struct returned through the frame */
#include <stdio.h>
#include <string.h>
#include <stdint.h>

static uint32_t ror(uint32_t x, int n) { return x >> n | x << (32 - n); }

static __attribute__((noinline)) void wipe(void *p, size_t n)
{
    memset(p, 0, n);
}

/* SHA-256's block, its constants made up: the message schedule's locals
   below w, where w[i - 15]'s displacement falls */
static void block(uint32_t h[8], const uint8_t *p)
{
    uint32_t w[64];
    for (int i = 0; i < 16; i++)
        w[i] = (uint32_t)p[4 * i] << 24 | p[4 * i + 1] << 16 | p[4 * i + 2] << 8 | p[4 * i + 3];
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = ror(w[i - 15], 7) ^ ror(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = ror(w[i - 2], 17) ^ ror(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = ror(e, 6) ^ ror(e, 11) ^ ror(e, 25);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = hh + S1 + ch + (uint32_t)i * 0x9e3779b9u + w[i];
        uint32_t S0 = ror(a, 2) ^ ror(a, 13) ^ ror(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        hh = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }
    h[0] += a, h[1] += b, h[2] += c, h[3] += d;
    h[4] += e, h[5] += f, h[6] += g, h[7] += hh;
    wipe(w, sizeof(w));
}

static uint32_t schedule(const uint8_t *p)
{
    uint32_t h[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    block(h, p);
    return h[0] ^ h[3] ^ h[7];
}

static __attribute__((noinline)) void fill(char *p, int n, int v)
{
    memset(p, v, n);
}

typedef struct { long x, y; } P2;

static __attribute__((noinline)) P2 mkp(long x) { P2 r = { x, x * 3 }; return r; }

static long frames(int k)
{
    long t = k;
    char one[24], two[40];
    int i;
    {
        int s = k * 2;
        long u = s + 1;
        t += u;
    }
    {
        double d = k * 0.5;
        t += (long)(d * 4);
    }
    fill(one, sizeof one, k);
    fill(two, sizeof two, k + 1);
    for (i = 0; i < (int)sizeof two; i++)
        t += two[i] - (i < (int)sizeof one ? one[i] : 0);
    {
        P2 q = mkp(t);
        t += q.y - q.x;
    }
    return t;
}

int main(void)
{
    uint8_t msg[64];
    int i;
    uint32_t h = 0;
    long f = 0;
    for (i = 0; i < 64; i++)
        msg[i] = (uint8_t)(i * 7 + 3);
    for (i = 0; i < 10; i++) {
        msg[i] ^= (uint8_t)h;
        h += schedule(msg);
    }
    for (i = 0; i < 20; i++)
        f += frames(i);
    printf("%08x %ld\n", h, f);
    return 0;
}
