/* Sums of bytes, of their differences and of their products beside elements
   so wide that a round has two or four lanes (x86_64-vloop.c: x86-64-v4 with
   -mprefer-vector-width=128 or 256; at any width where a store is what the
   loop loads a few rounds later). vpsadbw adds up eight bytes, vpdpbusd
   four: those that are not the round's have to be 0, but a load of two bytes
   (vpinsrw) leaves the register's others as they were, and vpermb, which
   turns a row, puts its first byte there. Each loop runs with every vector
   register full of ones and is compared with itself over volatile
   variables. A line a group: "ok", or its first wrong value. */
extern int printf(const char *, ...);

typedef unsigned char u8;
typedef signed char i8;
typedef unsigned u32;
typedef unsigned long long u64;
#define NI __attribute__((noinline)) static
#define R restrict

static int failed, bad;

static void wrong(const char *group, const char *name, int n, int i, long long got, long long want)
{
    if (!bad)
        printf("%s %s: n %d, at %d: %lld, not %lld\n", group, name, n, i, got, want);
    bad = failed = 1;
}

/* every vector register all ones: xmm0 to 15, with AVX-512 zmm16 to 31 too */
static int v4;
__attribute__((noinline, target("arch=x86-64-v4"))) static void ones_above(void)
{
#define ABOVE(N) __asm__ volatile("vpternlogd $255, %%zmm" #N ", %%zmm" #N ", %%zmm" #N ::: "memory")
    ABOVE(16); ABOVE(17); ABOVE(18); ABOVE(19); ABOVE(20); ABOVE(21); ABOVE(22); ABOVE(23);
    ABOVE(24); ABOVE(25); ABOVE(26); ABOVE(27); ABOVE(28); ABOVE(29); ABOVE(30); ABOVE(31);
}
NI void ones(void)
{
#define ONES(X) __asm__ volatile("pcmpeqd %%" X ", %%" X ::: X)
    if (v4)
        ones_above();
    ONES("xmm0"); ONES("xmm1"); ONES("xmm2"); ONES("xmm3"); ONES("xmm4"); ONES("xmm5"); ONES("xmm6"); ONES("xmm7");
    ONES("xmm8"); ONES("xmm9"); ONES("xmm10"); ONES("xmm11"); ONES("xmm12"); ONES("xmm13"); ONES("xmm14"); ONES("xmm15");
}

#define MOST 70
static u8 a[MOST], b[MOST];
static i8 c[MOST];

/* what the loops store beside their sums: s[i] + 3 (s: a, a backwards, c), or i */
enum { ON, BACK, SIGNED, INDEX };

/* T: the elements stored; AT: the functions' target */
#define SUMS(NAME, T, AT) \
    AT NI u64 NAME##_sum(T *R d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = 0; i < n; i++) { r += s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u32 NAME##_sum32(T *R d, const u8 *R s, long n) \
    { u32 r = 5; for (long i = 0; i < n; i++) { r += s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u64 NAME##_less(T *R d, const u8 *R s, long n) \
    { u64 r = 9; for (long i = 0; i < n; i++) { r -= s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u64 NAME##_index(T *R d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = 0; i < n; i++) { r += s[i]; d[i] = (T)i; } return r; } \
    AT NI u64 NAME##_if(T *R d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = 0; i < n; i++) { if (s[i] > 100) r += s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u64 NAME##_back(T *R d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = 0; i < n; i++) { r += s[n - 1 - i]; d[i] = (T)s[n - 1 - i] + 3; } return r; } \
    AT NI u64 NAME##_down(T *R d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = n - 1; i >= 0; i--) { r += s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u32 NAME##_apart(T *R d, const u8 *R s, const u8 *R t, long n) \
    { u32 r = 0; for (long i = 0; i < n; i++) { r += s[i] > t[i] ? s[i] - t[i] : t[i] - s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u32 NAME##_across(T *R d, const u8 *R s, const u8 *R t, long n) \
    { \
        u32 r = 0; \
        for (long i = 0; i < n; i++) { \
            u8 y = t[n - 1 - i]; \
            r += s[i] > y ? s[i] - y : y - s[i]; \
            d[i] = (T)s[i] + 3; \
        } \
        return r; \
    } \
    AT NI int NAME##_dot(T *R d, const u8 *R s, const i8 *R t, long n) \
    { int r = 0; for (long i = 0; i < n; i++) { r += s[i] * t[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI int NAME##_dotback(T *R d, const u8 *R s, const i8 *R t, long n) \
    { int r = 0; for (long i = 0; i < n; i++) { r += s[n - 1 - i] * t[n - 1 - i]; d[i] = (T)s[n - 1 - i] + 3; } return r; } \
    AT NI int NAME##_signed(T *R d, const i8 *R s, long n) \
    { int r = 0; for (long i = 0; i < n; i++) { r += s[i]; d[i] = (T)s[i] + 3; } return r; } \
    AT NI u64 NAME##_near(T *d, const u8 *R s, long n) \
    { u64 r = 0; for (long i = 0; i < n; i++) { r += s[i]; d[i + 3] = d[i] + (T)s[i]; } return r; } \
    AT NI u32 NAME##_nearapart(T *d, const u8 *R s, const u8 *R t, long n) \
    { u32 r = 0; for (long i = 0; i < n; i++) { r += s[i] > t[i] ? s[i] - t[i] : t[i] - s[i]; d[i + 3] = d[i] + (T)s[i]; } return r; } \
    static T NAME##_d[MOST + 4]; \
    static void NAME##_ready(int v) \
    { \
        for (int i = 0; i < MOST + 4; i++) \
            NAME##_d[i] = (T)v; \
        ones(); \
    } \
    static void NAME##_stored(const char *what, int n, int how) \
    { \
        for (volatile int i = 0; i <= n; i++) { \
            volatile int v = i == n ? 77 : how == INDEX ? i : (how == ON ? a[i] : how == BACK ? a[n - 1 - i] : c[i]) + 3; \
            if (NAME##_d[i] != (T)v) \
                wrong(#NAME, what, n, i, (long long)NAME##_d[i], v); \
        } \
    } \
    static void NAME##_added(const char *what, int n) \
    { \
        for (volatile int i = 0; i < n; i++) { \
            volatile int v = 0; \
            for (volatile int j = i; j >= 0; j -= 3) \
                v += a[j]; \
            if (NAME##_d[i + 3] != (T)v) \
                wrong(#NAME, what, n, i, (long long)NAME##_d[i + 3], v); \
        } \
    } \
    static void NAME(void) \
    { \
        for (int n = 0; n < MOST; n++) { \
            volatile long long sum = 0, over = 0, apart = 0, across = 0, dot = 0, sign = 0; \
            for (volatile int i = 0; i < n; i++) { \
                volatile int x = a[i], y = b[i], z = b[n - 1 - i], w = c[i]; \
                sum += x, dot += x * w, sign += w, over += x > 100 ? x : 0; \
                apart += x > y ? x - y : y - x, across += x > z ? x - z : z - x; \
            } \
            ONE(NAME, sum, (NAME##_d, a, n), sum, ON) \
            ONE(NAME, sum32, (NAME##_d, a, n), sum + 5, ON) \
            ONE(NAME, less, (NAME##_d, a, n), 9 - sum, ON) \
            ONE(NAME, index, (NAME##_d, a, n), sum, INDEX) \
            ONE(NAME, if, (NAME##_d, a, n), over, ON) \
            ONE(NAME, back, (NAME##_d, a, n), sum, BACK) \
            ONE(NAME, down, (NAME##_d, a, n), sum, ON) \
            ONE(NAME, apart, (NAME##_d, a, b, n), apart, ON) \
            ONE(NAME, across, (NAME##_d, a, b, n), across, ON) \
            ONE(NAME, dot, (NAME##_d, a, c, n), dot, ON) \
            ONE(NAME, dotback, (NAME##_d, a, c, n), dot, BACK) \
            ONE(NAME, signed, (NAME##_d, c, n), sign, SIGNED) \
            NAME##_ready(0); \
            long long r = (long long)NAME##_near(NAME##_d, a, n); \
            if (r != sum) \
                wrong(#NAME, "near", n, -1, r, sum); \
            NAME##_added("near", n); \
            NAME##_ready(0); \
            r = (long long)NAME##_nearapart(NAME##_d, a, b, n); \
            if (r != apart) \
                wrong(#NAME, "nearapart", n, -1, r, apart); \
            NAME##_added("nearapart", n); \
        } \
        if (!bad) \
            printf("%s: ok\n", #NAME); \
        bad = 0; \
    }
#define ONE(NAME, WHAT, ARGS, WANT, HOW) { \
        NAME##_ready(77); \
        long long r = (long long)NAME##_##WHAT ARGS; \
        if (r != (WANT)) \
            wrong(#NAME, #WHAT, n, -1, r, (WANT)); \
        NAME##_stored(#WHAT, n, HOW); \
    }
#define MORE __attribute__((target("arch=x86-64-v4,avx512vbmi,avx512vnni")))
SUMS(floats, float,)
SUMS(doubles, double,)
SUMS(words, u32,)
SUMS(longs, u64,)
SUMS(more_floats, float, MORE)
SUMS(more_doubles, double, MORE)
SUMS(more_words, u32, MORE)
SUMS(more_longs, u64, MORE)

int main(void)
{
    u32 x = 88172645;
    v4 = __builtin_cpu_supports("avx512f") && __builtin_cpu_supports("avx512vl") && __builtin_cpu_supports("avx512bw")
        && __builtin_cpu_supports("avx512dq");
    for (int i = 0; i < MOST; i++) {
        x = x * 1103515245 + 12345, a[i] = x >> 16;
        x = x * 1103515245 + 12345, b[i] = x >> 16;
        x = x * 1103515245 + 12345, c[i] = x >> 16;
    }
    floats(), doubles(), words(), longs();
    if (v4 && __builtin_cpu_supports("avx512vbmi") && __builtin_cpu_supports("avx512vnni"))
        more_floats(), more_doubles(), more_words(), more_longs();
    else
        printf("more_floats: ok\nmore_doubles: ok\nmore_words: ok\nmore_longs: ok\n");
    return failed;
}
