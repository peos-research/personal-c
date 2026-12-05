/* __atomic_ builtins made inline (gen_atomic_inline: in the code
   generator's calls without the IR, in the IR's lowering with it): each
   operation on 1, 2, 4 and 8 bytes, its result and the atom after, each
   memory order of a store, compare_exchange's both ways (the value seen
   stored to the expected on failure), values with the high bit set (the
   result extended as its type says), and four threads adding,
   subtracting, or-ing and exchanging at once (the sums exact). The
   expected output is gcc's. */
#include <pthread.h>
#include <stdio.h>

#define OPS(T, N) \
    __attribute__((noinline)) static void ops_##N(T init, T v) \
    { \
        T a = init, e, r; \
        unsigned long long h = 0; \
        r = __atomic_load_n(&a, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r; \
        r = __atomic_load_n(&a, __ATOMIC_ACQUIRE); h = h * 31 + (unsigned long long)r; \
        __atomic_store_n(&a, v, __ATOMIC_RELAXED); h = h * 31 + (unsigned long long)a; \
        __atomic_store_n(&a, init, __ATOMIC_RELEASE); h = h * 31 + (unsigned long long)a; \
        __atomic_store_n(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)a; \
        a = init; \
        r = __atomic_exchange_n(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        a = init; \
        r = __atomic_fetch_add(&a, v, __ATOMIC_RELAXED); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_add_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_fetch_sub(&a, v, __ATOMIC_ACQ_REL); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_sub_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_fetch_and(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        a = init; \
        r = __atomic_fetch_or(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_fetch_xor(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_fetch_nand(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        a = init; \
        r = __atomic_and_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        a = init; \
        r = __atomic_or_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_xor_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        r = __atomic_nand_fetch(&a, v, __ATOMIC_SEQ_CST); h = h * 31 + (unsigned long long)r + a; \
        a = init, e = init; \
        h = h * 31 + __atomic_compare_exchange_n(&a, &e, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); \
        h = h * 31 + (unsigned long long)a + e; \
        a = init, e = v; \
        h = h * 31 + __atomic_compare_exchange_n(&a, &e, v, 1, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED); \
        h = h * 31 + (unsigned long long)a + e; \
        printf(#N " %llu %lld\n", h, (long long)a); \
    }
OPS(signed char, s8)
OPS(unsigned char, u8)
OPS(short, s16)
OPS(unsigned short, u16)
OPS(int, s32)
OPS(unsigned, u32)
OPS(long long, s64)
OPS(unsigned long long, u64)

/* the result's use: as a condition, compared, in an expression */
__attribute__((noinline)) static int last_ref(int *refs)
{
    return __atomic_sub_fetch(refs, 1, __ATOMIC_ACQ_REL) == 0;
}

static int counter32;
static long long counter64;
static unsigned short counter16;
static unsigned char bits8;
static long long swaps;

static void *work(void *arg)
{
    long k = (long)arg, i;
    for (i = 0; i < 100000; i++) {
        __atomic_fetch_add(&counter32, 3, __ATOMIC_RELAXED);
        __atomic_add_fetch(&counter64, k + 1, __ATOMIC_SEQ_CST);
        __atomic_fetch_sub(&counter16, 1, __ATOMIC_RELAXED);
        if ((i & 255) == 0)
            __atomic_fetch_or(&bits8, (unsigned char)(1 << k), __ATOMIC_SEQ_CST);
        {
            long long seen = __atomic_load_n(&swaps, __ATOMIC_RELAXED);
            while (!__atomic_compare_exchange_n(&swaps, &seen, seen + 2, 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
                ;
        }
    }
    return NULL;
}

int main(void)
{
    pthread_t t[4];
    long k;
    int refs = 2;
    ops_s8(-100, 77); ops_s8(5, -3);
    ops_u8(200, 77); ops_u8(5, 250);
    ops_s16(-30000, 1234); ops_s16(7, -2);
    ops_u16(60000, 1234); ops_u16(7, 65000);
    ops_s32(-2000000000, 123456789); ops_s32(9, -5);
    ops_u32(4000000000u, 123456789); ops_u32(9, 4000000001u);
    ops_s64(-5000000000000LL, 1234567890123LL); ops_s64(11, -7);
    ops_u64(18000000000000000000ULL, 1234567890123ULL); ops_u64(11, 17000000000000000000ULL);
    printf("last %d", last_ref(&refs));
    printf(" %d\n", last_ref(&refs));
    for (k = 0; k < 4; k++)
        pthread_create(&t[k], NULL, work, (void *)k);
    for (k = 0; k < 4; k++)
        pthread_join(t[k], NULL);
    printf("%d %lld %u %u %lld\n", counter32, counter64, counter16, bits8, swaps);
    return 0;
}
