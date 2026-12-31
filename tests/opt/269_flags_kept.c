/* The flags of an add or a subtraction read by what follows it: the overflow by hand where the second operand is read for
 * the last time by the subtraction, and results that live in a stack slot and in a register (their store is between). */
#include <stdio.h>
typedef unsigned int u32;
typedef unsigned long u64;
typedef unsigned __int128 u128;
#define FAR __attribute__((noinline, noclone))
static long sink[4];
FAR void two(int a, int b) { sink[0] = a, sink[1] = b; }
FAR void three(long a, long b, long c) { sink[0] = a, sink[1] = b, sink[2] = c; }
FAR int echo(int a) { sink[3] += a; return a * 3 + 1; }

/* five addresses kept over a call, one in each register a call keeps (r12 and r13 have forms of their own) */
static int left;
FAR void fetch(const char *a, const char *b, const char *c, const char *d, const char *e)
{
    do {
        two(left, 2);
        __builtin_prefetch(a), __builtin_prefetch(b, 1), __builtin_prefetch(c, 0, 0), __builtin_prefetch(d, 0, 1), __builtin_prefetch(e, 0, 2);
    } while (--left > 0);
}

FAR int f1(int a, int b) { int t = a ^ b; int s = (u32)a - (u32)b; return ((a ^ s) & t) < 0 ? 77 : s; }
FAR void f2(int a, int b) { int t = a ^ b; int s = (u32)a - (u32)b; two(((a ^ s) & t) < 0, s); }
FAR void f3(int a, int b) { int t = a ^ b; int s = (u32)a - (u32)b; int r = ((a ^ s) & t) < 0; two(s, r + (a & 15)); }
FAR void f4(long a, long b) { long t = a ^ b; long s = (u64)a - (u64)b; long r = ((a ^ s) & t) < 0; three(r, s, a); }
FAR void f5(long a, long b, long c) { long t = b ^ c; long s = (u64)b - (u64)c; long r = ((b ^ s) & t) < 0; three(r, b, s + (a & 1)); }

#define V(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7) X(8) X(9) X(10) X(11) X(12) X(13)
#define D(i) u64 v##i = p[i];
#define S(i) p[i] = v##i;
#define K(i) v##i += v##i << 3;
#define NEAR v0 += s; v1 ^= s; v2 -= s; v3 += s * 3; v4 ^= s; v5 += s * v6; v7 += s * v8;

/* the sum read near and again after two calls, with fourteen values across them */
#define ONCE(name, r_) \
FAR u64 name(u64 *p, u64 a, u64 b, u64 c) \
{ \
    V(D) \
    u64 s, r; \
    r_; \
    NEAR r += echo(1); \
    r += echo(2) + s; \
    V(S) \
    return r; \
}
#define OV(f) ({ long s_; int o_ = f((long)a, (long)b, &s_); s = s_; o_; })
ONCE(q1, r = OV(__builtin_add_overflow))
ONCE(q2, r = OV(__builtin_sub_overflow))
ONCE(q3, (s = a + b, r = c + (s < a)))
ONCE(q4, (s = a - b, r = c - (a < b)))
ONCE(q5, ({ u128 w = ((u128)c << 64 | a) + b; s = (u64)w, r = (u64)(w >> 64); }))
ONCE(q6, ({ u128 w = ((u128)c << 64 | a) - ((u128)a << 64 | b); s = (u64)w, r = (u64)(w >> 64); }))
ONCE(q7, ({ s = a - b; r = a == b ? c : 5; }))
ONCE(q8, ({ s = a & b; r = s == 0 ? c : 5; }))

/* the same in a loop */
#define LOOP(name, r_) \
FAR u64 name(u64 *p, u64 a, u64 b, u64 c) \
{ \
    V(D) \
    u64 s = 0, r = 0, t = 0; \
    int i; \
    for (i = 0; i < 5; i++) { \
        r_; \
        t += r; \
        NEAR a += v5 + v6; b ^= v7 + v8; \
        if ((v9 & 7) == (u64)i) echo(i), a += s; \
        V(K) \
        b += s; \
    } \
    V(S) \
    return t + s; \
}
LOOP(l1, r = OV(__builtin_add_overflow))
LOOP(l2, r = OV(__builtin_sub_overflow))
LOOP(l3, (s = a + b, r = c + (s < a)))
LOOP(l4, (s = a - b, r = c - (a < b)))
LOOP(l5, ({ u128 w = ((u128)c << 64 | a) + b; s = (u64)w, r = (u64)(w >> 64); }))
LOOP(l6, ({ u128 w = ((u128)c << 64 | a) - ((u128)a << 64 | b); s = (u64)w, r = (u64)(w >> 64); }))

int main(void)
{
    static const long n[] = { 0, 1, -1, 5, 0x7fffffff, -0x7fffffffL - 1, 0x7fffffffffffffffL, -0x7fffffffffffffffL - 1 };
    static u64 (*const q[])(u64 *, u64, u64, u64) = { q1, q2, q3, q4, q5, q6, q7, q8, l1, l2, l3, l4, l5, l6 };
    int i, j, k, m;
    for (i = 0; i < 8; i++)
        for (j = 0; j < 8; j++) {
            printf("%d %d: %d", i, j, f1((int)n[i], (int)n[j]));
            f2((int)n[i], (int)n[j]), printf(" %ld %ld", sink[0], sink[1]);
            f3((int)n[i], (int)n[j]), printf(" %ld %ld", sink[0], sink[1]);
            f4(n[i], n[j]), printf(" %ld %lx %lx", sink[0], sink[1], sink[2]);
            f5(1, n[i], n[j]), printf(" %ld %lx %lx\n", sink[0], sink[1], sink[2]);
        }
    for (k = 0; k < (int)(sizeof q / sizeof *q); k++) {
        u64 all = 0;
        printf("%d:", k);
        for (i = 0; i < 8; i++)
            for (j = 0; j < 8; j++) {
                u64 p[14], h = 0;
                for (m = 0; m < 14; m++)
                    p[m] = m * 7 + i;
                if (j < 2)
                    printf(" %lx", q[k](p, n[i], n[j], 100));
                else
                    h = q[k](p, n[i], n[j], 100);
                for (m = 0; m < 14; m++)
                    h = h * 31 + p[m];
                all = all * 33 + h;
            }
        printf(" %lx %ld\n", all, sink[3]);
    }
    left = 3;
    fetch((char *)sink, (char *)sink + 1, (char *)sink + 2, (char *)sink + 3, (char *)sink + 4);
    printf("%d %ld %ld\n", left, sink[0], sink[1]);
    return 0;
}
