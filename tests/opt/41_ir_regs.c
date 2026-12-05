/* The allocator's coalescing and hints (PECC-IR.md IR.13, -fopt-irregs):
   chains of two-address operations in one register (ChaCha's quarter
   round), more live values than registers (a group taken apart, its
   members in registers and one slot, operations on the slot in place),
   values calls take and return, shift counts, divisions, and a
   comparison fused into its branch whose operands' lives ended (one in
   rax, the other loaded: xs_cmp) */
#include <stdio.h>
#include <stdint.h>

static uint32_t rol32(uint32_t x, int n) { return x << n | x >> (32 - n); }
static uint64_t rol64(uint64_t x, int n) { return x << n | x >> (64 - n); }

#define QR(a, b, c, d) (a += b, d ^= a, d = rol32(d, 16), c += d, b ^= c, b = rol32(b, 12), \
                        a += b, d ^= a, d = rol32(d, 8), c += d, b ^= c, b = rol32(b, 7))

static void chacha(uint32_t out[16], const uint32_t in[16])
{
    uint32_t x[16];
    int i;
    for (i = 0; i < 16; i++)
        x[i] = in[i];
    for (i = 0; i < 10; i++) {
        QR(x[0], x[4], x[8], x[12]); QR(x[1], x[5], x[9], x[13]);
        QR(x[2], x[6], x[10], x[14]); QR(x[3], x[7], x[11], x[15]);
        QR(x[0], x[5], x[10], x[15]); QR(x[1], x[6], x[11], x[12]);
        QR(x[2], x[7], x[8], x[13]); QR(x[3], x[4], x[9], x[14]);
    }
    for (i = 0; i < 16; i++)
        out[i] = x[i] + in[i];
}

/* BLAKE2b's G over 16 words: 64-bit chains, more values than registers */
#define G(a, b, c, d, m0, m1) (a = a + b + m0, d = rol64(d ^ a, 32), c += d, b = rol64(b ^ c, 40), \
                               a = a + b + m1, d = rol64(d ^ a, 48), c += d, b = rol64(b ^ c, 1))

static void mix(uint64_t v[16], const uint64_t m[16])
{
    int r;
    for (r = 0; r < 12; r++) {
        G(v[0], v[4], v[8], v[12], m[0], m[1]); G(v[1], v[5], v[9], v[13], m[2], m[3]);
        G(v[2], v[6], v[10], v[14], m[4], m[5]); G(v[3], v[7], v[11], v[15], m[6], m[7]);
        G(v[0], v[5], v[10], v[15], m[8], m[9]); G(v[1], v[6], v[11], v[12], m[10], m[11]);
        G(v[2], v[7], v[8], v[13], m[12], m[13]); G(v[3], v[4], v[9], v[14], m[14], m[15]);
    }
}

static __attribute__((noinline)) long twice(long x) { return 2 * x + 1; }
static __attribute__((noinline)) long pick(long a, long b, long c) { return a > b ? c : a - b; }

/* call results compared at a branch, shifts by a variable, divisions */
static long calls(long n)
{
    long s = 0, i;
    for (i = 0; i < n; i++) {
        long t = twice(i), u = pick(t, i * 3, s);
        if (u < t)
            s += u >> (i & 7);
        else
            s -= (t << (i & 5)) / (i | 1) + (t % 7);
        if (twice(s & 1023) == 77)
            s++;
    }
    return s;
}

int main(void)
{
    uint32_t in[16], out[16];
    uint64_t v[16], m[16];
    int i;
    for (i = 0; i < 16; i++) {
        in[i] = 0x9e3779b9u * (uint32_t)(i + 1);
        v[i] = 0x6a09e667f3bcc908ull * (uint64_t)(i + 3);
        m[i] = (uint64_t)i * 0x0101010101010101ull;
    }
    chacha(out, in);
    for (i = 0; i < 16; i++)
        printf("%08x%c", out[i], i % 8 == 7 ? '\n' : ' ');
    mix(v, m);
    for (i = 0; i < 16; i++)
        printf("%016llx%c", (unsigned long long)v[i], i % 4 == 3 ? '\n' : ' ');
    printf("%ld %ld\n", calls(100), calls(1000));
    return 0;
}
