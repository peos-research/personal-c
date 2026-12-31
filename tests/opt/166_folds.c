/* What pecc works out itself against what the machine does: __int128
   operations, the general-register builtins (tzcnt, bextr, pdep ...), the
   bit counts, byte swaps, CRC-32C and the math ones, each once with
   constants and once with the same values read from volatile objects. A
   difference is printed; the constant ones also as constant expressions
   (static initializers), which cannot be left to the program. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

typedef unsigned __int128 u128;
typedef __int128 s128;

static int bad, count;

static void check(const char *what, int line, const void *a, const void *b, int size)
{
    count++;
    if (memcmp(a, b, (size_t)size)) {
        bad++;
        printf("line %d: %s differs\n", line, what);
    }
}

#define Q(h, l) ((u128)(h) << 64 | (l))

/* one operation of a type on constants, on volatile objects and in a static
   initializer */
#define BIN(T, R, a, op, b) do {                                    \
        static const R still = (R)((T)(a) op (T)(b));               \
        volatile T va = (T)(a), vb = (T)(b);                        \
        R folded = (R)((T)(a) op (T)(b)), run = (R)(va op vb);      \
        check(#T " " #a " " #op " " #b, __LINE__, &folded, &run, (int)sizeof run); \
        check(#T " static " #a " " #op " " #b, __LINE__, &still, &run, (int)sizeof run); \
    } while (0)
#define SHIFT(T, a, op, n) do {                                     \
        static const T still = (T)(a) op (n);                       \
        volatile T va = (T)(a);                                     \
        volatile int vn = (n);                                      \
        T folded = (T)(a) op (n), run = va op vn;                   \
        check(#T " " #a " " #op " " #n, __LINE__, &folded, &run, (int)sizeof run); \
        check(#T " static " #a " " #op " " #n, __LINE__, &still, &run, (int)sizeof run); \
    } while (0)

#define PAIR(T, a, b)                                               \
    BIN(T, T, a, +, b); BIN(T, T, a, -, b); BIN(T, T, a, *, b);     \
    BIN(T, T, a, /, b); BIN(T, T, a, %, b); BIN(T, T, a, &, b);     \
    BIN(T, T, a, |, b); BIN(T, T, a, ^, b);                         \
    BIN(T, int, a, <, b); BIN(T, int, a, <=, b); BIN(T, int, a, >, b); \
    BIN(T, int, a, >=, b); BIN(T, int, a, ==, b); BIN(T, int, a, !=, b)
#define BOTH(a, b) PAIR(u128, a, b); PAIR(s128, a, b)
#define SHIFTS(a, n) SHIFT(u128, a, <<, n); SHIFT(u128, a, >>, n); SHIFT(s128, a, >>, n)

#define BIG Q(0x0123456789abcdefull, 0xfedcba9876543210ull)
#define NEG Q(0xfffffffffffffff0ull, 0x0000000000000001ull)
#define TOP Q(0x8000000000000000ull, 0x0000000000000001ull)
#define ALL Q(~0ull, ~0ull)

static void wide_pairs(void)
{
    BOTH(BIG, 7);
    BOTH(BIG, NEG);
    BOTH(NEG, BIG);
    BOTH(NEG, 1000003);
    BOTH(TOP, NEG);
    BOTH(ALL, TOP);
    BOTH(ALL, 0xffffffffffffffffull);
    BOTH(BIG, BIG);
    BOTH(3, TOP);
    BOTH(0, ALL);
    BOTH(Q(1, 0), Q(0, ~0ull));
}

static void wide_shifts(void)
{
    SHIFTS(BIG, 0);
    SHIFTS(BIG, 1);
    SHIFTS(NEG, 31);
    SHIFTS(NEG, 63);
    SHIFTS(NEG, 64);
    SHIFTS(BIG, 64);
    SHIFTS(TOP, 65);
    SHIFTS(BIG, 100);
    SHIFTS(TOP, 127);
}

/* a builtin of one or two arguments */
#define ONE(f, T, R, a) do {                                        \
        volatile T va = (a);                                        \
        R folded = f(a), run = f(va);                               \
        check(#f " " #a, __LINE__, &folded, &run, (int)sizeof run); \
    } while (0)
#define TWO(f, T, U, R, a, b) do {                                  \
        volatile T va = (a);                                        \
        volatile U vb = (b);                                        \
        R folded = f(a, b), run = f(va, vb);                        \
        check(#f " " #a ", " #b, __LINE__, &folded, &run, (int)sizeof run); \
    } while (0)

#define COUNTS(a)                                                   \
    ONE(__builtin_popcount, unsigned, int, (unsigned)(a));          \
    ONE(__builtin_popcountll, unsigned long long, int, a);          \
    ONE(__builtin_parity, unsigned, int, (unsigned)(a));            \
    ONE(__builtin_parityll, unsigned long long, int, a);            \
    ONE(__builtin_ffs, int, int, (int)(a));                         \
    ONE(__builtin_ffsll, long long, int, (long long)(a));           \
    ONE(__builtin_bswap16, unsigned short, unsigned short, (unsigned short)(a)); \
    ONE(__builtin_bswap32, unsigned, unsigned, (unsigned)(a));      \
    ONE(__builtin_bswap64, unsigned long long, unsigned long long, a)
#define ZEROS(a)                                                    \
    ONE(__builtin_clz, unsigned, int, (unsigned)(a));               \
    ONE(__builtin_clzll, unsigned long long, int, a);               \
    ONE(__builtin_ctz, unsigned, int, (unsigned)(a));               \
    ONE(__builtin_ctzll, unsigned long long, int, a)

static void counts(void)
{
    COUNTS(0ull);
    COUNTS(1ull);
    COUNTS(0x8000000080000000ull);
    COUNTS(0x0123456789abcdefull);
    COUNTS(~0ull);
    ZEROS(1ull);
    ZEROS(0x8000000080000000ull);
    ZEROS(0x0123456789abcdefull);
    ZEROS(0x00000f0000001000ull);
}

#define ROTATE(n)                                                   \
    TWO(__builtin_rotateleft8, unsigned char, unsigned char, unsigned char, 0x93, n); \
    TWO(__builtin_rotateright8, unsigned char, unsigned char, unsigned char, 0x93, n); \
    TWO(__builtin_rotateleft16, unsigned short, unsigned short, unsigned short, 0x9321, n); \
    TWO(__builtin_rotateright16, unsigned short, unsigned short, unsigned short, 0x9321, n); \
    TWO(__builtin_rotateleft32, unsigned, unsigned, unsigned, 0x93210fedu, n); \
    TWO(__builtin_rotateright32, unsigned, unsigned, unsigned, 0x93210fedu, n); \
    TWO(__builtin_rotateleft64, unsigned long long, unsigned long long, unsigned long long, 0x93210fed87654321ull, n); \
    TWO(__builtin_rotateright64, unsigned long long, unsigned long long, unsigned long long, 0x93210fed87654321ull, n)

static void rotates(void)
{
    ROTATE(0);
    ROTATE(1);
    ROTATE(7);
    ROTATE(8);
    ROTATE(33);
}

#define U32 unsigned
#define U64 unsigned long long
#define BMI(a)                                                      \
    ONE(__builtin_tzcnt_u32, U32, U32, (U32)(a)); ONE(__builtin_tzcnt_u64, U64, U64, a); \
    ONE(__builtin_blsr_u32, U32, U32, (U32)(a)); ONE(__builtin_blsr_u64, U64, U64, a); \
    ONE(__builtin_blsi_u32, U32, U32, (U32)(a)); ONE(__builtin_blsi_u64, U64, U64, a); \
    ONE(__builtin_blsmsk_u32, U32, U32, (U32)(a)); ONE(__builtin_blsmsk_u64, U64, U64, a); \
    ONE(__builtin_lzcnt_u32, U32, U32, (U32)(a)); ONE(__builtin_lzcnt_u64, U64, U64, a); \
    ONE(__builtin_popcnt_u32, U32, int, (U32)(a)); ONE(__builtin_popcnt_u64, U64, long long, a)
#define BMI2(f, a, b)                                               \
    TWO(__builtin_##f##_u32, U32, U32, U32, (U32)(a), (U32)(b));    \
    TWO(__builtin_##f##_u64, U64, U64, U64, a, b)

__attribute__((target("bmi,bmi2,lzcnt,popcnt")))
static void general(void)
{
    BMI(0ull);
    BMI(1ull);
    BMI(0x8000000080000000ull);
    BMI(0x0123456789abcde0ull);
    BMI(~0ull);
    BMI2(andn, 0xff00ff00ff00ff00ull, 0x0123456789abcdefull);
    BMI2(bextr, 0x0123456789abcdefull, 0x0804ull);
    BMI2(bextr, 0x0123456789abcdefull, 0x4000ull);
    BMI2(bextr, 0x0123456789abcdefull, 0x0820ull);
    BMI2(bextr, 0x0123456789abcdefull, 0xff44ull);
    BMI2(bextr, 0x0123456789abcdefull, 0x0003ull);
    BMI2(bzhi, 0x0123456789abcdefull, 0ull);
    BMI2(bzhi, 0x0123456789abcdefull, 13ull);
    BMI2(bzhi, 0x0123456789abcdefull, 32ull);
    BMI2(bzhi, 0x0123456789abcdefull, 200ull);
    BMI2(pdep, 0x0123456789abcdefull, 0xf0f0f0f00f0f0f0full);
    BMI2(pdep, 0x0123456789abcdefull, 0x8000000080000001ull);
    BMI2(pext, 0x0123456789abcdefull, 0xf0f0f0f00f0f0f0full);
    BMI2(pext, 0xfedcba9876543210ull, 0x8000000080000001ull);
}

__attribute__((target("sse4.2")))
static void crc(void)
{
    TWO(__builtin_crc32c_u8, U32, unsigned char, U32, 0xffffffffu, 0xa5);
    TWO(__builtin_crc32c_u16, U32, unsigned short, U32, 0x12345678u, 0xa55a);
    TWO(__builtin_crc32c_u32, U32, U32, U32, 0x12345678u, 0xdeadbeefu);
    TWO(__builtin_crc32c_u64, U64, U64, U64, 0x12345678ull, 0x0123456789abcdefull);
}

#define ROUND1(a)                                                   \
    ONE(__builtin_fabs, double, double, a); ONE(__builtin_fabsf, float, float, a##f); \
    ONE(__builtin_floor, double, double, a); ONE(__builtin_floorf, float, float, a##f); \
    ONE(__builtin_ceil, double, double, a); ONE(__builtin_ceilf, float, float, a##f); \
    ONE(__builtin_trunc, double, double, a); ONE(__builtin_truncf, float, float, a##f); \
    ONE(__builtin_round, double, double, a); ONE(__builtin_roundf, float, float, a##f); \
    ONE(__builtin_rint, double, double, a); ONE(__builtin_rintf, float, float, a##f); \
    ONE(__builtin_nearbyint, double, double, a); ONE(__builtin_nearbyintf, float, float, a##f); \
    ONE(__builtin_lrint, double, long, a); ONE(__builtin_lrintf, float, long, a##f); \
    ONE(__builtin_llrint, double, long long, a); ONE(__builtin_llrintf, float, long long, a##f)
#define MATH2(a, b)                                                 \
    TWO(__builtin_fmin, double, double, double, a, b);              \
    TWO(__builtin_fmax, double, double, double, a, b);              \
    TWO(__builtin_copysign, double, double, double, a, b);          \
    TWO(__builtin_fminf, float, float, float, (float)(a), (float)(b)); \
    TWO(__builtin_fmaxf, float, float, float, (float)(a), (float)(b)); \
    TWO(__builtin_copysignf, float, float, float, (float)(a), (float)(b))

static void math(void)
{
    ROUND1(0.0);
    ROUND1(0.5);
    ROUND1(1.5);
    ROUND1(2.5);
    ROUND1(-0.5);
    ROUND1(-2.5);
    ROUND1(-2.75);
    ROUND1(1234567.875);
    ROUND1(4503599627370497.0);
    ONE(__builtin_sqrt, double, double, 2.0);
    ONE(__builtin_sqrtf, float, float, 2.0f);
    ONE(__builtin_sqrt, double, double, 0.0);
    MATH2(1.0, 2.0);
    MATH2(-1.0, -2.0);
    MATH2(3.5, -3.5);
    MATH2(-0.25, 7.0);
    /* a NaN is the argument that does not count */
    {
        volatile double nan = (double)__nan__, three = 3;
        double a = __builtin_fmin((double)__nan__, 3.0), b = __builtin_fmax(3.0, (double)__nan__);
        double c = __builtin_fmin(nan, three), d = __builtin_fmax(three, nan);
        check("fmin of a NaN", __LINE__, &a, &c, 8);
        check("fmax of a NaN", __LINE__, &b, &d, 8);
        if (a != 3 || b != 3)
            bad++, printf("a NaN counted\n");
    }
}

int main(void)
{
    wide_pairs();
    wide_shifts();
    counts();
    rotates();
    __builtin_cpu_init();
    if (__builtin_cpu_supports("bmi2") && __builtin_cpu_supports("bmi") && __builtin_cpu_supports("popcnt"))
        general();
    if (__builtin_cpu_supports("sse4.2"))
        crc();
    math();
    printf("%s\n", bad ? "differences" : count > 700 ? "the same" : "too few");
    return 0;
}
