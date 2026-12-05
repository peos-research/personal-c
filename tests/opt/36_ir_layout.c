/* -fopt-irlayout (x86_64-ir.c's xs_layout): jumps in two bytes where they
   reach, padding before loop heads. Loops of every size around the reach
   of a rel8 (bodies of 0 to 40 statements), nested loops, loops entered by
   falling in and by a jump, a switch whose cases jump back and forth, a
   loop the vectorizer makes, a function with a cold part; each computes
   what gcc's build prints. */
#include <stdio.h>
#include <stdint.h>

static volatile int sink;

/* a loop whose body grows with K: its closing jump reaches or not */
#define BODY1(i) s = s * 31 + (uint32_t)(i) ^ (s >> 7);
#define BODY4(i) BODY1(i) BODY1(i + 1) BODY1(i + 2) BODY1(i + 3)
#define BODY16(i) BODY4(i) BODY4(i + 4) BODY4(i + 8) BODY4(i + 12)

static uint32_t grow0(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY1(i) } return s; }
static uint32_t grow4(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY4(i) } return s; }
static uint32_t grow8(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY4(i) BODY4(i * 3) } return s; }
static uint32_t grow12(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY4(i) BODY4(i * 3) BODY4(i ^ 5) } return s; }
static uint32_t grow16(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY16(i) } return s; }
static uint32_t grow20(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY16(i) BODY4(i * 7) } return s; }
static uint32_t grow24(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY16(i) BODY4(i * 7) BODY4(i + 9) } return s; }
static uint32_t grow32(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY16(i) BODY16(i * 5) } return s; }
static uint32_t grow40(int n) { uint32_t s = 1; for (int i = 0; i < n; i++) { BODY16(i) BODY16(i * 5) BODY4(i) BODY4(i + 2) } return s; }

/* nested loops, the inner ones of several sizes, an early exit */
static uint64_t nest(const uint8_t *p, int n)
{
    uint64_t h = 0;
    for (int a = 0; a < n; a++) {
        for (int b = 0; b < a; b++) {
            h += p[(a * 7 + b) & 255];
            for (int c = 0; c < (b & 3); c++)
                h ^= h << 3 | p[c];
        }
        if (h == 12345)
            break;
        while (h & 1)
            h = (h >> 1) + a;
    }
    return h;
}

/* a switch in a loop: cases before and after the dispatch */
static uint64_t vm(const uint8_t *p, int n)
{
    uint64_t acc = 1, r = 3;
    for (int k = 0; k < n; k++) {
        switch ((p[k & 255] + k) % 9) {
        case 0: acc += r; break;
        case 1: acc ^= acc >> 5; break;
        case 2: acc *= 5; break;
        case 3: r = acc & 63; break;
        case 4: acc -= r; continue;
        case 5: acc = acc << 3 | acc >> 61; break;
        case 6: r += 11; break;
        case 7: if (acc & 2) { acc++; break; } acc--; break;
        default: acc += p[k & 255]; break;
        }
        acc ^= (uint64_t)k;
    }
    return acc ^ r;
}

/* a loop the vectorizer takes, and its scalar tail */
static int64_t vsum(const int32_t *a, int n, int32_t x)
{
    int64_t s = 0;
    for (int i = 0; i < n; i++)
        s += a[i] ^ x;
    return s;
}

/* do-while and a loop entered by falling in */
static uint32_t dw(uint32_t x)
{
    uint32_t c = 0;
    do {
        x = x * 1103515245u + 12345u;
        c += x >> 28;
    } while (c < 1000);
    return x ^ c;
}

/* a rarely taken path in a loop (cold code), gotos backwards */
static int gotos(int n)
{
    int i = 0, t = 0;
again:
    t += i * i;
    if (++i < n)
        goto again;
    if (t < 0) {
        sink = t;
        printf("never\n");
    }
    return t;
}

int main(void)
{
    static uint8_t bytes[256];
    static int32_t ints[1000];
    uint32_t r = 7;
    for (int i = 0; i < 256; i++)
        r = r * 1664525u + 1013904223u, bytes[i] = (uint8_t)(r >> 24);
    for (int i = 0; i < 1000; i++)
        r = r * 1664525u + 1013904223u, ints[i] = (int32_t)r >> 4;
    for (int n = 0; n < 40; n += 13)
        printf("grow %d: %u %u %u %u %u %u %u %u %u\n", n, grow0(n), grow4(n), grow8(n), grow12(n),
               grow16(n), grow20(n), grow24(n), grow32(n), grow40(n));
    printf("nest %llu %llu\n", (unsigned long long)nest(bytes, 0), (unsigned long long)nest(bytes, 60));
    printf("vm %llu %llu\n", (unsigned long long)vm(bytes, 1), (unsigned long long)vm(bytes, 5000));
    for (int n = 0; n < 1000; n += 333)
        printf("vsum %d: %lld\n", n, (long long)vsum(ints, n, n * 17));
    printf("dw %u %u\n", dw(1), dw(99));
    printf("gotos %d %d\n", gotos(1), gotos(100));
    return 0;
}
