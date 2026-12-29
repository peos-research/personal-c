/* How often a loop turns: loops of constant steps and bounds, started from
   an outer loop's counter, inlined into it, for every start from 0 on, so
   that some end exactly on the bound and some past it. What each gives is
   compared with the same loop over volatile variables, which no
   optimization may count for. A line a case: "ok", or the first wrong
   value; the exit status says it too (the OS's test line cc-loops).

   -O2 of 2026-12-28 failed it: `sized`, whose second table was
   7 7 7 7 7 7 7 7 10 ... for 7 7 7 7 7 7 7 10 10 ... (libxaac's encoder
   broke by it), and the turns_ cases that count down by 3, 5, 6 and 7:
   xv_ivcanon (-fopt-irvector) took each step from -1 to -8 for a power of
   two, and shifted the distance by the next one's bits. Fixed; other
   constants below 0 are 163_negative_steps.c's. */
extern int printf(const char *, ...);

#define MANY 64

static int failed;

static void compare(const char *name, const int *got, const int *want, int n)
{
    for (int i = 0; i < n; i++) {
        if (got[i] != want[i]) {
            printf("%s: from %d: %d, not %d\n", name, i, got[i], want[i]);
            failed = 1;
            return;
        }
    }
    printf("%s: ok\n", name);
}

/* the loop as it was found: one function, two sets of constants */
static int bits(int count, int kind)
{
    int len = (kind == 2 ? 3 : 5);
    int most = (kind == 2 ? 7 : 31);
    int sum, left;
    sum = 4;
    left = count;
    while (left >= 0) {
        sum += len;
        left -= most;
    }
    return (sum);
}

__attribute__((noinline)) static void sized(int *l, int *s)
{
    int i;
    for (i = 0; i <= 51; i++) {
        l[i] = bits(i, 0);
    }
    for (i = 0; i <= 15; i++) {
        s[i] = bits(i, 2);
    }
}

__attribute__((noinline)) static int bits_slow(volatile int left, volatile int len, volatile int most)
{
    volatile int sum = 4;
    while (left >= 0) {
        sum += len;
        left -= most;
    }
    return sum;
}

/* NAME: for i of N rounds: T t = FIRST; while (WHILE) { b += ADD; t = NEXT; } with t's last value too */
#define LOOP(NAME, N, T, FIRST, WHILE, NEXT, ADD) \
    static int NAME##_in(int i) \
    { \
        int b = 1; \
        T t = (T)(FIRST); \
        while (WHILE) { \
            b += ADD; \
            t = (T)(NEXT); \
        } \
        return b * 1000 + (int)t; \
    } \
    __attribute__((noinline)) static void NAME##_fast(int *a) \
    { \
        for (int i = 0; i < N; i++) \
            a[i] = NAME##_in(i); \
    } \
    __attribute__((noinline)) static void NAME##_slow(int *a) \
    { \
        for (volatile int i = 0; i < N; i++) { \
            volatile int b = 1; \
            volatile T t = (T)(FIRST); \
            while (WHILE) { \
                b += ADD; \
                t = (T)(NEXT); \
            } \
            a[i] = b * 1000 + (int)t; \
        } \
    } \
    static void NAME(void) \
    { \
        static int got[MANY], want[MANY]; \
        NAME##_fast(got); \
        NAME##_slow(want); \
        compare(#NAME, got, want, N); \
    }

/* each step: down to and past 0, up to a bound, with and without the bound itself, in the types there are */
#define STEP(S) \
    LOOP(down_ge_##S, 16, int, i, t >= 0, t - S, 3) \
    LOOP(down_gt_##S, 16, int, i, t > 0, t - S, 3) \
    LOOP(down_ge_long_##S, 52, int, i, t >= 0, t - S, 1) \
    LOOP(down_ge_i64_##S, 16, long long, i, t >= 0, t - S, 3) \
    LOOP(down_ge_i16_##S, 16, short, i, t >= 0, t - S, 3) \
    LOOP(down_u32_##S, 52, unsigned, i, t >= S, t - S, 3) \
    LOOP(up_lt_##S, 16, int, i, t < 40, t + S, 3) \
    LOOP(up_le_##S, 16, int, i, t <= 40, t + S, 3) \
    LOOP(up_lt_long_##S, 64, int, i, t < 63, t + S, 1) \
    LOOP(up_u64_##S, 52, unsigned long long, i, t <= 51, t + S, 5) \
    LOOP(up_neg_##S, 32, int, i - 20, t <= 0, t + S, 3) \
    LOOP(down_off_##S, 32, int, 2 * i + 5, t >= 5, t - S, 3) \
    static void step_##S(void) \
    { \
        down_ge_##S(), down_gt_##S(), down_ge_long_##S(), down_ge_i64_##S(), down_ge_i16_##S(), down_u32_##S(); \
        up_lt_##S(), up_le_##S(), up_lt_long_##S(), up_u64_##S(), up_neg_##S(), down_off_##S(); \
    }

/* the count alone, which the vectorizer takes: comparisons in lanes, at the bound, one under and one over it.
   ROUNDS turns a loop inside, CHOICE has none. */
#define TABLE(NAME, N, T, VALUE) \
    __attribute__((noinline)) static void NAME##_fast(T *a) \
    { \
        for (int i = 0; i < N; i++) \
            a[i] = (T)(VALUE); \
    } \
    __attribute__((noinline)) static void NAME##_slow(int *a) \
    { \
        for (volatile int i = 0; i < N; i++) \
            a[i] = (int)(T)(VALUE); \
    } \
    static void NAME(void) \
    { \
        static T fast[MANY]; \
        static int got[MANY], want[MANY]; \
        NAME##_fast(fast); \
        NAME##_slow(want); \
        for (int i = 0; i < N; i++) \
            got[i] = (int)fast[i]; \
        compare(#NAME, got, want, N); \
    }
#define CHOICE(NAME, N, T, X, K) \
    TABLE(NAME##_ge, N, T, (X) >= (K) ? 10 : 7) \
    TABLE(NAME##_gt, N, T, (X) > (K) ? 10 : 7) \
    TABLE(NAME##_le, N, T, (X) <= (K) ? 10 : 7) \
    TABLE(NAME##_lt, N, T, (X) < (K) ? 10 : 7) \
    TABLE(NAME##_eq, N, T, (X) == (K) ? 10 : 7) \
    TABLE(NAME##_ne, N, T, (X) != (K) ? 10 : 7) \
    static void NAME(void) \
    { \
        NAME##_ge(), NAME##_gt(), NAME##_le(), NAME##_lt(), NAME##_eq(), NAME##_ne(); \
    }
CHOICE(at_7, 16, int, i, 7)
CHOICE(at_31, 52, int, i, 31)
CHOICE(less_7, 16, int, i - 7, 0)
CHOICE(from_7, 16, int, 7 - i, 0)
CHOICE(unsigned_7, 16, int, (unsigned)i, 7u)
CHOICE(wraps_7, 16, int, (unsigned)i - 7u, 3u)
CHOICE(wide_7, 16, long long, (long long)i - 7, 0)

/* quotients and remainders in lanes: such a loop may be counted by one */
#define DIVIDE(K) \
    TABLE(div_##K, 64, int, i / K) \
    TABLE(mod_##K, 64, int, i % K) \
    TABLE(div_off_##K, 64, int, (i + K - 1) / K) \
    TABLE(div_neg_##K, 64, int, (i - 32) / K) \
    TABLE(div_u_##K, 64, unsigned, (unsigned)i / K) \
    TABLE(div_big_##K, 64, unsigned, (0u - (unsigned)i) / K) \
    TABLE(div_times_##K, 64, int, i / K * 3 + 4) \
    TABLE(div_if_##K, 64, int, i >= K ? (i - K) / K + 1 : 0) \
    TABLE(div_16_##K, 64, short, (short)i / K) \
    TABLE(div_64_##K, 64, long long, (long long)i / K) \
    static void divide_##K(void) \
    { \
        div_##K(), mod_##K(), div_off_##K(), div_neg_##K(), div_u_##K(), div_big_##K(), div_times_##K(), div_if_##K(); \
        div_16_##K(), div_64_##K(); \
    }
DIVIDE(3)
DIVIDE(5)
DIVIDE(7)
DIVIDE(8)
DIVIDE(10)

/* for i of N rounds: what a loop of S a turn, tested by WHILE, adds up to */
#define ROUNDS(NAME, N, T, FIRST, WHILE, NEXT) \
    static int NAME##_in(int i) \
    { \
        int b = 4; \
        T t = (T)(FIRST); \
        while (WHILE) { \
            b += 3; \
            t = (T)(NEXT); \
        } \
        return b; \
    } \
    __attribute__((noinline)) static int NAME##_out(int i) \
    { \
        volatile int b = 4; \
        volatile T t = (T)(FIRST); \
        while (WHILE) { \
            b += 3; \
            t = (T)(NEXT); \
        } \
        return b; \
    } \
    __attribute__((noinline)) static void NAME##_fast(int *a) \
    { \
        for (int i = 0; i < N; i++) \
            a[i] = NAME##_in(i); \
    } \
    static void NAME(void) \
    { \
        static int got[MANY], want[MANY]; \
        NAME##_fast(got); \
        for (int i = 0; i < N; i++) \
            want[i] = NAME##_out(i); \
        compare(#NAME, got, want, N); \
    }
#define TURNS(S) \
    ROUNDS(turns_ge_##S, 16, int, i, t >= 0, t - S) \
    ROUNDS(turns_gt_##S, 16, int, i, t > 0, t - S) \
    ROUNDS(turns_le_##S, 16, int, i, t <= 15, t + S) \
    ROUNDS(turns_lt_##S, 16, int, i, t < 15, t + S) \
    ROUNDS(turns_u_##S, 16, unsigned, i, t >= S, t - S) \
    ROUNDS(turns_long_##S, 52, int, i, t >= 0, t - S) \
    ROUNDS(turns_ne_##S, 16, int, i * S, t != 0, t - S) \
    ROUNDS(turns_ne_up_##S, 16, int, i * -S, t != 0, t + S) \
    ROUNDS(turns_i64_##S, 16, long long, i, t > 0, t - S) \
    static void turns_##S(void) \
    { \
        turns_ge_##S(), turns_gt_##S(), turns_le_##S(), turns_lt_##S(), turns_u_##S(), turns_long_##S(); \
        turns_ne_##S(), turns_ne_up_##S(), turns_i64_##S(); \
    }
TURNS(1)
TURNS(2)
TURNS(3)
TURNS(4)
TURNS(5)
TURNS(6)
TURNS(7)
TURNS(8)
TURNS(15)
TURNS(31)

STEP(1)
STEP(2)
STEP(3)
STEP(4)
STEP(5)
STEP(6)
STEP(7)
STEP(8)
STEP(31)

int main(void)
{
    static int l[52], s[16], wl[52], ws[16];
    sized(l, s);
    for (int i = 0; i < 52; i++)
        wl[i] = bits_slow(i, 5, 31);
    for (int i = 0; i < 16; i++)
        ws[i] = bits_slow(i, 3, 7);
    compare("sized, first", l, wl, 52);
    compare("sized, second", s, ws, 16);
    at_7();
    at_31();
    less_7();
    from_7();
    unsigned_7();
    wraps_7();
    wide_7();
    divide_3();
    divide_5();
    divide_7();
    divide_8();
    divide_10();
    turns_1();
    turns_2();
    turns_3();
    turns_4();
    turns_5();
    turns_6();
    turns_7();
    turns_8();
    turns_15();
    turns_31();
    step_1();
    step_2();
    step_3();
    step_4();
    step_5();
    step_6();
    step_7();
    step_8();
    step_31();
    return failed;
}
