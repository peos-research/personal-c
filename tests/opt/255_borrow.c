/* What a borrowed parameter reaches is written by nothing else (OPTI_IRBORROW): taken from the name of the file a
 * definition is in, a .pc or .ph, and its restrict. Loads kept over stores of other pointers, through addresses made
 * in several steps. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint32_t u32; typedef uint64_t u64; typedef int64_t i64;
#define N __attribute__((noinline))
static u32 global[64];

#line 1 "borrow_shapes.pc"
N static u32 steps(const u32 *restrict p, u32 *q, i64 a, i64 b)
{
    const u32 *r = p + a;
    u32 s = r[b];
    q[b] = s + 1;
    s += r[b] * 3;
    q[a] = s;
    return s + r[b] * 5 + r[a - b];
}
N static u32 back(const u32 *restrict p, u32 *q, i64 a, i64 b)
{
    const u32 *r = p - a;
    u32 s = r[b];
    q[b] = s + 1;
    s += r[b] * 3;
    q[1] = s;
    return s + r[b] * 5;
}
N static u32 bytes(const u8 *restrict p, u8 *q, i64 a, i64 b, i64 c)
{
    const u8 *r = p + a + b;
    u32 s = r[c];
    q[a] = (u8)(s + 1);
    s += r[c] * 3;
    q[b - a + c] = (u8)s;
    const u8 *t = r - a;
    s += t[c];
    q[c] = (u8)s;
    return s + t[c] * 5 + r[c] * 7;
}
N static u32 both(u32 *restrict p, u32 *restrict q, const u32 *t, i64 a, i64 b)
{
    u32 *x = p + a * 2 + b, *y = q - a + b;
    *x = 5;
    *y = 6;
    u32 s = *x * 3 + *y;
    global[a] = s;
    s += t[b];
    x[1] = s, y[1] = s + 1;
    s += t[b] * 3 + global[a];
    x[a] = s;
    return s + y[1] * 5 + x[1] * 7 + global[a];
}
N static u64 loop(const u64 *restrict p, u64 *q, i64 a, i64 b, int n)
{
    u64 s = 0;
    for (int i = 0; i < n; i++) {
        s += p[a + b + 3] ^ p[a - b + 5];
        q[i] = s;
        q[a + i] ^= p[a * 4 + b];
    }
    return s;
}
N static u64 table(u64 *restrict p, const u64 *t, i64 a, i64 b, int n)
{
    u64 s = 0;
    u64 *x = &p[a * 4 + b];
    for (int i = 0; i < n; i++) {
        *x += t[i];
        global[i & 63] = (u32)*x;
        s ^= *x + t[i + b];
        x[1] = s;
    }
    return s + *x;
}
N static u64 no_param(const u64 *restrict p, i64 a, u64 **where, i64 b)
{
    u64 *q = *where + a;
    u64 s = p[b + a];
    q[b] = s;
    s += p[b + a] * 3;
    *where = q + b;
    return s + p[b + a];
}
N static void copy(u32 *restrict to, const u32 *restrict from, i64 a, i64 b, int n) { for (int i = 0; i < n; i++) to[a + b + i] = from[a - b + i] + from[a + b + i]; }
#line 200 "252_borrow.c"

static u64 hash(const void *p, size_t n) { u64 h = 1; for (size_t i = 0; i < n; i++) h = h * 0x100000001b3ull ^ ((const u8 *)p)[i]; return h; }
int main(void)
{
    static u32 p[64], q[64], t[64]; static u64 l[64], m[64]; static u8 b[64], c[64];
    for (int i = 0; i < 6; i++) {
        for (int k = 0; k < 64; k++) p[k] = k * 77 + i, q[k] = k, t[k] = k * k, l[k] = k * 0x123456789ull, m[k] = k ^ i, b[k] = (u8)(k * 5), c[k] = (u8)(k + i);
        printf("%u %u %u\n", steps(p, q, 9, i), back(p + 20, q, i, 5), bytes(b + 9, c, i, 7, 3));
        printf("%u\n", both(p, q + 9, t, i, 4));
        printf("%llx\n", (unsigned long long)loop(l, m, i, 2, 20));
        printf("%llx\n", (unsigned long long)table(l, m, i, 3, 30));
        u64 *w = m;
        printf("%llx", (unsigned long long)no_param(l, i, &w, 7));
        printf(" %d\n", (int)(w - m));
        copy(p, t, 8, i, 30);
        printf("%llx %llx %llx %llx %llx\n", (unsigned long long)hash(p, sizeof p), (unsigned long long)hash(q, sizeof q), (unsigned long long)hash(l, sizeof l),
               (unsigned long long)hash(m, sizeof m), (unsigned long long)hash(c, sizeof c));
    }
    printf("%llx\n", (unsigned long long)hash(global, sizeof global));
    return 0;
}
