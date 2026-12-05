/* Stores of 8, 16 and 32 bits whose value was extended or masked first
   (ir_masks: the store keeps only its low bits, so a zero or sign
   extension from as many bits or more, or an and keeping all of them, is
   dropped): `*p++ = (uint8_t)x` as Wuffs writes pixels. And what must stay:
   a mask without all the store's bits, an extension from fewer bits than
   the store keeps, the extended value read again after the store. */
#include <stdio.h>
#include <string.h>

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;

static u64 rs = 0x853c49e6748fea9bull;
static u32 rnd(void)
{
    rs ^= rs << 13, rs ^= rs >> 7, rs ^= rs << 17;
    return (u32)(rs >> 11);
}

/* the cases the rule takes */
static __attribute__((noinline)) void bytes(u8 *dp, const u8 *a, const u8 *b, int n, u32 oc)
{
    int i;
    for (i = 0; i < n; i++) {
        u32 sv = 9u * a[i] + 3u * b[i];
        *dp++ = (u8)((sv + 3u * a[i + 1] + b[i + 1] + 8u) >> 4);
        *dp++ = (u8)((sv + 3u * a[i] + b[i] + oc) >> 4);
    }
}

static __attribute__((noinline)) void halves(u16 *dp, const u32 *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        dp[2 * i] = (u16)(s[i] * 2654435761u >> 7);
        dp[2 * i + 1] = (u16)(s[i] & 0x1ffffu);         /* an and with all 16 bits and more */
    }
}

static __attribute__((noinline)) void words(u32 *dp, const u64 *s, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        dp[3 * i] = (u32)(s[i] >> 13);
        dp[3 * i + 1] = (u32)(long long)(int)(s[i] >> 3);  /* sign extension from 32 bits */
        dp[3 * i + 2] = (u32)(s[i] & 0xffffffffffull);
    }
}

/* the cases it must leave: the mask lacks a bit the store keeps, the
   extension is from fewer bits than the store keeps, the extended value
   is read after the store too */
static __attribute__((noinline)) u64 kept(u8 *b8, u16 *b16, u32 *b32, const u32 *s, int n)
{
    u64 sum = 0;
    int i;
    for (i = 0; i < n; i++) {
        u32 z = (u8)(s[i] >> 3);
        b8[i] = (u8)(s[i] & 0x7fu);                     /* bit 7 cleared */
        b16[i] = (u16)(u8)s[i];                         /* from 8 bits: the high byte is 0 */
        b32[i] = (u32)(signed char)(s[i] >> 5);         /* from 8 bits, sign-extended */
        b16[n + i] = (u16)(short)(signed char)s[i];
        b8[n + i] = (u8)z;
        sum += z;                                       /* read again */
    }
    return sum;
}

static u64 hash(const void *p, int n)
{
    const u8 *b = p;
    u64 h = 1469598103934665603ull;
    int i;
    for (i = 0; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h;
}

int main(void)
{
    static u8 a[257], b[257], d8[512], k8[128];
    static u16 d16[256], k16[128];
    static u32 s32[128], d32[192], k32[64];
    static u64 s64[64];
    u64 sum;
    int i;
    for (i = 0; i < 257; i++)
        a[i] = (u8)rnd(), b[i] = (u8)rnd();
    for (i = 0; i < 128; i++)
        s32[i] = rnd() ^ rnd() << 17;
    for (i = 0; i < 64; i++)
        s64[i] = (u64)rnd() << 40 ^ (u64)rnd() << 13 ^ rnd();
    bytes(d8, a, b, 256, 7);
    halves(d16, s32, 128);
    words(d32, s64, 64);
    sum = kept(k8, k16, k32, s32, 64);
    printf("bytes  %016llx\n", hash(d8, sizeof d8));
    printf("halves %016llx\n", hash(d16, sizeof d16));
    printf("words  %016llx\n", hash(d32, sizeof d32));
    printf("kept   %016llx %016llx %016llx %llu\n", hash(k8, sizeof k8), hash(k16, sizeof k16),
           hash(k32, sizeof k32), sum);
    printf("first  %02x %02x %04x %04x %08x %08x %08x\n", d8[0], d8[1], d16[0], d16[1], d32[0], d32[1], d32[2]);
    printf("kfirst %02x %04x %08x %04x %02x\n", k8[0], k16[0], k32[0], k16[64], k8[64]);
    return 0;
}
