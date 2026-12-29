/* Constants below 0 where the optimizer asks for a power of two or takes an
   absolute value: elements read backwards at every stride (the lanes of
   x86-64-v4: x86_64-vloop.c xw_addr), signed divisions by negative
   constants (its IR_SDIV), and loops that count down by S while a pointer
   goes up (x86_64-ir.c xv_ivcanon). The same with constants above 0 beside
   them. Each loop is compared with itself over volatile variables, which no
   optimization may change. A line a group: "ok", or its first wrong value;
   the exit status says it too (the OS's test line cc-steps). */
extern int printf(const char *, ...);

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long long u64;
#define NI __attribute__((noinline)) static
#define R restrict

static int failed, bad;

static void wrong(const char *name, int n, int i, long long got, long long want)
{
    if (!bad)
        printf("%s: n %d, at %d: %lld, not %lld\n", name, n, i, got, want);
    bad = failed = 1;
}

static void group(const char *name)
{
    if (!bad)
        printf("%s: ok\n", name);
    bad = 0;
}

static u64 seed = 88172645463325252ull;
static u64 rnd(void)
{
    seed ^= seed << 13, seed ^= seed >> 7, seed ^= seed << 17;
    return seed;
}

/* ---- strides: K elements of T a round, up and down, one element, two of
   a group, and into elements of T's own size ---- */
#define MOST 140
#define MID (8 * MOST + 16)
static u64 room[2 * MID];
static u32 out[MOST + 8];
static const int counts[] = { 0, 1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 33, 63, 64, 65, 100, 128, 139, 140 };

#define STRIDE(NAME, T, K) \
    NI void NAME##_up(u32 *R d, const T *R s, int n) { for (int i = 0; i < n; i++) d[i] = s[(K) * i]; } \
    NI void NAME##_long(u32 *R d, const T *R s, long n) { for (long i = 0; i < n; i++) d[i] = s[(K) * i + 1]; } \
    NI void NAME##_down(u32 *R d, const T *R s, int n) { for (int i = n - 1; i >= 0; i--) d[i] = s[(K) * i]; } \
    NI void NAME##_two(u32 *R d, const T *R s, int n) \
    { for (int i = 0; i < n; i++) d[i] = s[(K) * i] * 3u + s[(K) * i + 1]; } \
    NI void NAME##_own(T *R d, const T *R s, int n) { for (int i = 0; i < n; i++) d[i] = s[(K) * i]; } \
    NI u32 NAME##_sum(const T *R s, int n) { u32 t = 0; for (int i = 0; i < n; i++) t += s[(K) * i]; return t; } \
    static void NAME(void) \
    { \
        const T *s = (const T *)room + MID; \
        static T own[MOST + 8]; \
        for (unsigned c = 0; c < sizeof counts / sizeof *counts; c++) { \
            int n = counts[c]; \
            volatile int k = K; \
            volatile u32 t = 0; \
            NAME##_up(out, s, n); \
            for (volatile int i = 0; i < n; i++) \
                if (out[i] != s[k * i]) \
                    wrong(#NAME "_up", n, i, out[i], s[k * i]); \
            NAME##_long(out, s, n); \
            for (volatile int i = 0; i < n; i++) \
                if (out[i] != s[k * i + 1]) \
                    wrong(#NAME "_long", n, i, out[i], s[k * i + 1]); \
            NAME##_down(out, s, n); \
            for (volatile int i = 0; i < n; i++) \
                if (out[i] != s[k * i]) \
                    wrong(#NAME "_down", n, i, out[i], s[k * i]); \
            NAME##_two(out, s, n); \
            for (volatile int i = 0; i < n; i++) \
                if (out[i] != s[k * i] * 3u + s[k * i + 1]) \
                    wrong(#NAME "_two", n, i, out[i], s[k * i] * 3u + s[k * i + 1]); \
            NAME##_own(own, s, n); \
            for (volatile int i = 0; i < n; i++) { \
                if (own[i] != s[k * i]) \
                    wrong(#NAME "_own", n, i, own[i], s[k * i]); \
                t += s[k * i]; \
            } \
            if (NAME##_sum(s, n) != t) \
                wrong(#NAME "_sum", n, n, NAME##_sum(s, n), t); \
        } \
    }
#define STRIDES(T) \
    STRIDE(T##_back1, T, -1) STRIDE(T##_back2, T, -2) STRIDE(T##_back3, T, -3) STRIDE(T##_back4, T, -4) \
    STRIDE(T##_back5, T, -5) STRIDE(T##_back6, T, -6) STRIDE(T##_back7, T, -7) STRIDE(T##_back8, T, -8) \
    STRIDE(T##_on1, T, 1) STRIDE(T##_on2, T, 2) STRIDE(T##_on3, T, 3) STRIDE(T##_on4, T, 4) \
    STRIDE(T##_on5, T, 5) STRIDE(T##_on6, T, 6) STRIDE(T##_on7, T, 7) STRIDE(T##_on8, T, 8) \
    static void T##_strides(void) \
    { \
        T##_back1(), T##_back2(), T##_back3(), T##_back4(), T##_back5(), T##_back6(), T##_back7(), T##_back8(); \
        group("strides back, " #T); \
        T##_on1(), T##_on2(), T##_on3(), T##_on4(), T##_on5(), T##_on6(), T##_on7(), T##_on8(); \
        group("strides on, " #T); \
    }
STRIDES(u8)
STRIDES(u16)
STRIDES(u32)

/* pixels of 3 bytes, a row mirrored */
struct rgb { u8 r, g, b; };
NI void mirror(u32 *R d, const struct rgb *R s, int n)
{
    for (int i = 0; i < n; i++)
        d[i] = s[n - 1 - i].r << 16 | s[n - 1 - i].g << 8 | s[n - 1 - i].b;
}
static void pixels(void)
{
    const struct rgb *s = (const struct rgb *)room;
    for (int n = 0; n <= MOST; n++) {
        mirror(out, s, n);
        for (volatile int i = 0; i < n; i++) {
            const volatile struct rgb *p = &s[n - 1 - i];
            u32 w = (u32)p->r << 16 | (u32)p->g << 8 | p->b;
            if (out[i] != w)
                wrong("mirror", n, i, out[i], w);
        }
    }
    group("pixels mirrored");
}

/* ---- divisions ---- */
#define NX 512
static int x32[NX], y32[NX];
static long long x64[NX], y64[NX];

static void values(int k)
{
    static const int edge[] = { 0, 1, -1, 2, -2, 0x7fffffff, 0x7ffffffe, -0x7fffffff, -0x7fffffff - 1, 0x40000000, -0x40000000 };
    for (int i = 0; i < NX; i++) {
        long long v;
        if (i < 11)
            v = edge[i];
        else if (i < 311)       /* the multiples of k, and beside them */
            v = (long long)((i - 11) / 3 - 50) * k + (i - 11) % 3 - 1;
        else
            v = (long long)rnd() >> rnd() % 63;
        x32[i] = (int)(u32)v, x64[i] = v;
    }
}

#define DIVIDE(NAME, K) \
    NI int NAME##_q(int x) { return x / (K); } \
    NI int NAME##_r(int x) { return x % (K); } \
    NI long long NAME##_lq(long long x) { return x / (K); } \
    NI long long NAME##_lr(long long x) { return x % (K); } \
    NI void NAME##_vq(int *R d, const int *R a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] / (K); } \
    NI void NAME##_vr(int *R d, const int *R a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] % (K); } \
    NI void NAME##_vlq(long long *R d, const long long *R a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] / (K); } \
    NI void NAME##_vlr(long long *R d, const long long *R a, int n) { for (int i = 0; i < n; i++) d[i] = a[i] % (K); } \
    static void NAME(void) \
    { \
        volatile int k = K; \
        volatile long long l = K; \
        values(K); \
        for (int i = 0; i < NX; i++) { \
            if (NAME##_q(x32[i]) != x32[i] / k) \
                wrong(#NAME " int /", 1, x32[i], NAME##_q(x32[i]), x32[i] / k); \
            if (NAME##_r(x32[i]) != x32[i] % k) \
                wrong(#NAME " int %", 1, x32[i], NAME##_r(x32[i]), x32[i] % k); \
            if (NAME##_lq(x64[i]) != x64[i] / l) \
                wrong(#NAME " long long /", 1, i, NAME##_lq(x64[i]), x64[i] / l); \
            if (NAME##_lr(x64[i]) != x64[i] % l) \
                wrong(#NAME " long long %", 1, i, NAME##_lr(x64[i]), x64[i] % l); \
        } \
        NAME##_vq(y32, x32, NX); \
        for (int i = 0; i < NX; i++) \
            if (y32[i] != x32[i] / k) \
                wrong(#NAME " int / in a loop", NX, x32[i], y32[i], x32[i] / k); \
        NAME##_vr(y32, x32, NX); \
        for (int i = 0; i < NX; i++) \
            if (y32[i] != x32[i] % k) \
                wrong(#NAME " int % in a loop", NX, x32[i], y32[i], x32[i] % k); \
        NAME##_vlq(y64, x64, NX); \
        for (int i = 0; i < NX; i++) \
            if (y64[i] != x64[i] / l) \
                wrong(#NAME " long long / in a loop", NX, i, y64[i], x64[i] / l); \
        NAME##_vlr(y64, x64, NX); \
        for (int i = 0; i < NX; i++) \
            if (y64[i] != x64[i] % l) \
                wrong(#NAME " long long % in a loop", NX, i, y64[i], x64[i] % l); \
        group(#NAME); \
    }
#define BOTH(K) DIVIDE(by_##K, K) DIVIDE(by_minus_##K, -K)
BOTH(2) BOTH(3) BOTH(4) BOTH(5) BOTH(6) BOTH(7) BOTH(8) BOTH(10) BOTH(16) BOTH(64) BOTH(100) BOTH(641) BOTH(1024)
BOTH(65535) BOTH(65536) BOTH(1073741824) BOTH(2147483647)

/* ---- a counter down (or up) by S, a pointer up: how many are stored, and what ---- */
#define FILL(NAME, T, FIRST, WHILE, NEXT) \
    NI void NAME##_set(int *p, T n, int v) { T t = (T)(FIRST); while (WHILE) { *p++ = v; t = (T)(NEXT); } } \
    NI void NAME##_copy(int *R p, const int *R q, T n) { T t = (T)(FIRST); while (WHILE) { *p++ = *q++ + 1; t = (T)(NEXT); } } \
    NI int NAME##_sum(const int *q, T n) { int s = 0; T t = (T)(FIRST); while (WHILE) { s += *q++; t = (T)(NEXT); } return s; } \
    static void NAME(void) \
    { \
        static int a[160]; \
        for (int m = 0; m <= 150; m++) { \
            volatile T n = (T)m, t = (T)(FIRST); \
            volatile int turns = 0, sum = 0; \
            while (WHILE) { \
                sum += x32[turns]; \
                turns++; \
                t = (T)(NEXT); \
            } \
            for (int i = 0; i < 160; i++) \
                a[i] = -1; \
            NAME##_set(a, n, 7); \
            for (volatile int i = 0; i < 160; i++) \
                if (a[i] != (i < turns ? 7 : -1)) \
                    wrong(#NAME "_set", m, i, a[i], i < turns ? 7 : -1); \
            for (int i = 0; i < 160; i++) \
                a[i] = -1; \
            NAME##_copy(a, x32, n); \
            for (volatile int i = 0; i < 160; i++) \
                if (a[i] != (i < turns ? x32[i] + 1 : -1)) \
                    wrong(#NAME "_copy", m, i, a[i], i < turns ? x32[i] + 1 : -1); \
            if (NAME##_sum(x32, n) != sum) \
                wrong(#NAME "_sum", m, turns, NAME##_sum(x32, n), sum); \
        } \
    }
#define FILLS(S) \
    FILL(gt_##S, int, n, t > 0, t - S) \
    FILL(ge_##S, int, n, t >= S, t - S) \
    FILL(ge0_##S, int, n, t >= 0, t - S) \
    FILL(ne_##S, int, n * S, t != 0, t - S) \
    FILL(gt64_##S, long long, n, t > 0, t - S) \
    FILL(geu_##S, u32, n, t >= S, t - S) \
    FILL(ge_low_##S, int, n - 0x7fffffff - 1 + S, t >= -0x7fffffff - 1 + S, t - S) \
    FILL(lt_##S, int, 0, t < n, t + S) \
    FILL(neup_##S, int, n * -S, t != 0, t + S) \
    FILL(lt64_##S, long long, 0, t < n, t + S) \
    static void fills_##S(void) \
    { \
        gt_##S(), ge_##S(), ge0_##S(), ne_##S(), gt64_##S(), geu_##S(), ge_low_##S(); \
        lt_##S(), neup_##S(), lt64_##S(); \
        group("a pointer up, steps of " #S); \
    }
FILLS(1) FILLS(2) FILLS(3) FILLS(4) FILLS(5) FILLS(6) FILLS(7) FILLS(8) FILLS(9) FILLS(12) FILLS(16)

int main(void)
{
    for (int i = 0; i < 2 * MID; i++)
        room[i] = rnd();
    u8_strides(), u16_strides(), u32_strides();
#define RUN(K) by_##K(), by_minus_##K()
    RUN(2), RUN(3), RUN(4), RUN(5), RUN(6), RUN(7), RUN(8), RUN(10), RUN(16), RUN(64), RUN(100), RUN(641), RUN(1024);
    RUN(65535), RUN(65536), RUN(1073741824), RUN(2147483647);
    for (int i = 0; i < NX; i++)
        x32[i] = (int)(rnd() % 100000);
    fills_1(), fills_2(), fills_3(), fills_4(), fills_5(), fills_6(), fills_7(), fills_8(), fills_9(), fills_12(), fills_16();
    /* (last: the pecc of 2026-12-28 made an invalid instruction of it) */
    pixels();
    return failed;
}
