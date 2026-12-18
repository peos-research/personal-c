/* Functions that move the stack pointer by a run-time amount in the IR
   (IR_SPSET, PECC-IR.md 4): variable-length arrays of several sizes and
   element alignments (16 and below, 32 and 64: the front aligns them
   beyond the stack's 16 by hand; pecc aligns 32-byte vectors to 16), alloca in a loop, a VLA with calls of
   more than six arguments (on the stack after it moved) and of an
   over-aligned struct on the stack (the caller aligns rsp itself, its
   value in a slot), nested scopes and loops that give the room back each
   round (a leak would overflow the stack), a goto out of a VLA's scope,
   a VLA beside vector locals and in a function with a char buffer (the
   stack protector), a VLA whose size is 0 at first. The expected output
   is gcc's. */
#include <alloca.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define NI __attribute__((noinline)) static

typedef int v8si __attribute__((vector_size(32)));
typedef float v4sf __attribute__((vector_size(16)));
struct big { _Alignas(32) long a[4]; };

static unsigned mix(unsigned h, long v) { return (h ^ (unsigned)v) * 16777619u + (unsigned)(v >> 32); }

NI long sum7(long a, long b, long c, long d, long e, long f, long g, long h, double x, long i)
{
    return a + 2 * b + 3 * c + 4 * d + 5 * e + 6 * f + 7 * g + 8 * h + (long)(x * 10) + 9 * i;
}

NI long take_big(int k, long a, long b, long c, long d, long e, long f, struct big s, long t)
{
    return k + a - b + c - d + e - f + s.a[0] * 3 + s.a[1] * 5 + s.a[2] * 7 + s.a[3] * 11 + t * 13
           + (((uintptr_t)&s & 31) != 0) * 100000;
}

NI long use_arr(const int *a, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++)
        s = s * 3 + a[i];
    return s;
}

/* several sizes, element types and alignments */
NI unsigned sizes(int n)
{
    unsigned h = 2166136261u;
    char c[n + 1];
    short s[n * 2 + 3];
    int i4[n];
    long l[n + 5];
    double d[n | 1];
    v8si v[n / 4 + 1];
    char a64[n + 7] __attribute__((aligned(64)));
    struct big sb[n / 3 + 1];
    for (int i = 0; i <= n; i++)
        c[i] = (char)(i * 7);
    for (int i = 0; i < n * 2 + 3; i++)
        s[i] = (short)(i * 1001);
    for (int i = 0; i < n; i++)
        i4[i] = i * i - 5;
    for (int i = 0; i < n + 5; i++)
        l[i] = (long)i << 33 | i;
    for (int i = 0; i < (n | 1); i++)
        d[i] = i * 0.5;
    for (int i = 0; i < n / 4 + 1; i++)
        v[i] = (v8si){ i, i + 1, i + 2, i + 3, i + 4, i + 5, i + 6, i + 7 } * 3;
    for (int i = 0; i < n + 7; i++)
        a64[i] = (char)(i ^ 0x5a);
    for (int i = 0; i < n / 3 + 1; i++)
        for (int k = 0; k < 4; k++)
            sb[i].a[k] = i * 4 + k + n;
    for (int i = 0; i <= n; i++)
        h = mix(h, c[i]);
    for (int i = 0; i < n * 2 + 3; i++)
        h = mix(h, s[i]);
    for (int i = 0; i < n; i++)
        h = mix(h, i4[i]);
    for (int i = 0; i < n + 5; i++)
        h = mix(h, l[i]);
    for (int i = 0; i < (n | 1); i++)
        h = mix(h, (long)(d[i] * 4));
    for (int i = 0; i < n / 4 + 1; i++)
        for (int k = 0; k < 8; k++)
            h = mix(h, v[i][k]);
    for (int i = 0; i < n + 7; i++)
        h = mix(h, a64[i]);
    for (int i = 0; i < n / 3 + 1; i++)
        h = mix(h, sb[i].a[i & 3]);
    h = mix(h, ((uintptr_t)sb & 31) == 0);
    h = mix(h, ((uintptr_t)a64 & 63) == 0);
    h = mix(h, (long)sizeof c + (long)sizeof s + (long)sizeof i4 + (long)sizeof l + (long)sizeof d + (long)sizeof v);
    return h;
}

/* alloca in a loop: each round's room stays until the function returns */
NI long alloca_loop(int n)
{
    long s = 0;
    int *keep[16];
    for (int i = 0; i < n && i < 16; i++) {
        int *p = alloca((i + 1) * sizeof *p);
        for (int k = 0; k <= i; k++)
            p[k] = i * 100 + k;
        keep[i] = p;
        s += use_arr(p, i + 1);
    }
    for (int i = 0; i < n && i < 16; i++)
        s += keep[i][i] - keep[i][0];
    return s;
}

/* calls with stack arguments after the VLA moved the stack */
NI long vla_calls(int n)
{
    int a[n];
    long r = 0;
    for (int i = 0; i < n; i++)
        a[i] = i * 3 + 1;
    r += sum7(a[0], a[n - 1], n, 4, 5, 6, 7, use_arr(a, n), 2.5, a[n / 2]);
    {
        double b[n + 2];
        for (int i = 0; i < n + 2; i++)
            b[i] = i * 1.25;
        r += sum7(1, 2, 3, 4, 5, 6, (long)b[n], 8, b[1], 10);
        r += use_arr(a, n);
    }
    struct big s = { { a[0], a[1 % n], n, 9 } };
    r += take_big(n, 1, 2, 3, 4, 5, 6, s, r & 1023);
    return r;
}

/* an over-aligned struct on the stack without a VLA (the caller aligns
   rsp, keeps it in a slot) */
NI long aligned_call(int n)
{
    struct big s = { { n, n * 2, n * 3, n * 4 } };
    long r = take_big(1, 2, 3, 4, 5, 6, 7, s, 8);
    s.a[2] = r;
    return r + take_big(n, n, n, n, n, n, n, s, n);
}

/* a VLA each round of a loop, the room given back each time; nested
   scopes; break, continue and goto out of them */
NI long rounds(int n, int len)
{
    long s = 0;
    for (int i = 0; i < n; i++) {
        char buf[len + (i & 7)];
        memset(buf, i & 0xff, sizeof buf);
        s += buf[len / 2] + (long)sizeof buf;
        if (i % 5 == 1)
            continue;
        {
            int inner[(i & 3) + 1];
            for (int k = 0; k < (i & 3) + 1; k++)
                inner[k] = k + i;
            s += use_arr(inner, (i & 3) + 1);
            if (i % 7 == 3) {
                long deep[len / 8 + 1];
                deep[0] = s;
                deep[len / 8] = i;
                s = deep[0] + deep[len / 8];
                if (i == n - 2)
                    goto out;
            }
            if (i == 150000)
                break;
        }
    }
out:
    return s;
}

/* vector locals beside a VLA */
NI float vec_locals(int n)
{
    n %= 50;
    v4sf acc = { 0, 0, 0, 0 };
    v8si iv = { 1, 2, 3, 4, 5, 6, 7, 8 };
    float a[n * 4];
    for (int i = 0; i < n * 4; i++)
        a[i] = (float)i / 4;
    for (int i = 0; i < n; i++) {
        v4sf x;
        memcpy(&x, &a[i * 4], sizeof x);
        acc += x * x;
        iv = iv * 3 + i;
    }
    return acc[0] + acc[1] + acc[2] + acc[3] + (float)(iv[0] & 1023) + (float)(iv[7] & 511);
}

/* a char buffer (the stack protector's) and a VLA, copied into */
NI unsigned guarded(const char *src, int n)
{
    char fixed[24];
    char var[n + 1];
    unsigned h = 0;
    strncpy(fixed, src, sizeof fixed - 1);
    fixed[sizeof fixed - 1] = 0;
    for (int i = 0; i < n; i++)
        var[i] = src[i % (int)strlen(src)];
    var[n] = 0;
    for (int i = 0; fixed[i]; i++)
        h = h * 31 + (unsigned char)fixed[i];
    for (int i = 0; var[i]; i++)
        h = h * 33 + (unsigned char)var[i];
    return h;
}

/* recursion: each level's VLA below its caller's */
NI long rec(int depth, int n)
{
    int a[n];
    for (int i = 0; i < n; i++)
        a[i] = depth * 10 + i;
    if (depth == 0)
        return use_arr(a, n);
    return rec(depth - 1, n + 1) + a[n - 1];
}

int main(void)
{
    static const int ns[] = { 1, 2, 3, 4, 7, 8, 15, 16, 17, 31, 32, 33, 63, 64, 65, 100, 255, 256, 1000 };
    for (unsigned k = 0; k < sizeof ns / sizeof *ns; k++) {
        int n = ns[k];
        printf("%d: sizes %u alloca %ld calls %ld aligned %ld vec %.3f rec %ld\n", n, sizes(n), alloca_loop(n),
               vla_calls(n), aligned_call(n), vec_locals(n), rec(n % 9, n % 13 + 1));
    }
    printf("rounds %ld %ld %ld\n", rounds(10, 5), rounds(200000, 1000), rounds(5000, 64));
    printf("guarded %u %u %u\n", guarded("hello", 3), guarded("a longer string than the buffer", 50),
           guarded("x", 1));
    printf("sizes 0: %u\n", sizes(0));
    return 0;
}
