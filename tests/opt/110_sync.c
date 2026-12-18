/* gcc's __sync builtins (pecc's peccdefs.h, on the __atomic ones):
   fetch_and_add, sub, or, and, xor, nand and their *_and_fetch forms,
   bool and val compare_and_swap, lock_test_and_set, lock_release,
   synchronize, on chars, shorts, ints, longs, long longs (signed and
   unsigned) and pointers, single-threaded results and what memory holds
   after, arguments evaluated once; then two threads counting with
   fetch_and_add, a compare_and_swap loop and a lock of lock_test_and_set
   and lock_release. The expected output is gcc's. */
#include <pthread.h>
#include <stdio.h>

static int evals;
#define ONCE(p) (evals++, (p))

#define OPS(T, name, a0, v0)                                                                   \
    static void name(void)                                                                     \
    {                                                                                          \
        T x = (a0), r1, r2, r3, r4, r5, r6, n1, n2, n3, n4, n5, n6;                            \
        T v = (v0);                                                                            \
        r1 = __sync_fetch_and_add(ONCE(&x), v); n1 = x;                                        \
        r2 = __sync_fetch_and_sub(ONCE(&x), v + 1); n2 = x;                                    \
        r3 = __sync_fetch_and_or(ONCE(&x), v); n3 = x;                                         \
        r4 = __sync_fetch_and_and(ONCE(&x), (T)~(T)3); n4 = x;                                 \
        r5 = __sync_fetch_and_xor(ONCE(&x), v); n5 = x;                                        \
        r6 = __sync_fetch_and_nand(ONCE(&x), v); n6 = x;                                       \
        printf("%s fetch_and %lld %lld %lld %lld %lld %lld | %lld %lld %lld %lld %lld %lld\n", \
               #T, (long long)r1, (long long)r2, (long long)r3, (long long)r4, (long long)r5,  \
               (long long)r6, (long long)n1, (long long)n2, (long long)n3, (long long)n4,      \
               (long long)n5, (long long)n6);                                                  \
        x = (a0);                                                                              \
        r1 = __sync_add_and_fetch(ONCE(&x), v); n1 = x;                                        \
        r2 = __sync_sub_and_fetch(ONCE(&x), v + 1); n2 = x;                                    \
        r3 = __sync_or_and_fetch(ONCE(&x), v); n3 = x;                                         \
        r4 = __sync_and_and_fetch(ONCE(&x), (T)~(T)3); n4 = x;                                 \
        r5 = __sync_xor_and_fetch(ONCE(&x), v); n5 = x;                                        \
        r6 = __sync_nand_and_fetch(ONCE(&x), v); n6 = x;                                       \
        printf("%s and_fetch %lld %lld %lld %lld %lld %lld | %lld %lld %lld %lld %lld %lld\n", \
               #T, (long long)r1, (long long)r2, (long long)r3, (long long)r4, (long long)r5,  \
               (long long)r6, (long long)n1, (long long)n2, (long long)n3, (long long)n4,      \
               (long long)n5, (long long)n6);                                                  \
        x = (a0);                                                                              \
        r1 = __sync_bool_compare_and_swap(ONCE(&x), (T)(a0 + 1), v); n1 = x;                   \
        r2 = __sync_bool_compare_and_swap(ONCE(&x), (T)(a0), v); n2 = x;                       \
        r3 = __sync_val_compare_and_swap(ONCE(&x), (T)(a0), (T)7); n3 = x;                     \
        r4 = __sync_val_compare_and_swap(ONCE(&x), v, (T)7); n4 = x;                           \
        r5 = __sync_lock_test_and_set(ONCE(&x), (T)1); n5 = x;                                 \
        __sync_lock_release(ONCE(&x)); n6 = x;                                                 \
        __sync_synchronize();                                                                  \
        printf("%s cas %lld %lld %lld %lld %lld | %lld %lld %lld %lld %lld %lld\n", #T,        \
               (long long)r1, (long long)r2, (long long)r3, (long long)r4, (long long)r5,      \
               (long long)n1, (long long)n2, (long long)n3, (long long)n4, (long long)n5,      \
               (long long)n6);                                                                 \
    }

OPS(signed char, ops_sc, -100, 77)
OPS(unsigned char, ops_uc, 200, 77)
OPS(short, ops_s, -30000, 1234)
OPS(unsigned short, ops_us, 65000, 1234)
OPS(int, ops_i, -2000000000, 123456789)
OPS(unsigned, ops_u, 4000000000u, 123456789)
OPS(long, ops_l, -9000000000000000000l, 1234567890123l)
OPS(unsigned long long, ops_ull, 18000000000000000000ull, 1234567890123ull)

static long cnt, cas_cnt, plain, sum;
static int lock;

static void *worker(void *arg)
{
    long i, add = (long)arg;
    for (i = 0; i < 20000; i++) {
        long o;
        __sync_fetch_and_add(&cnt, add);
        do
            o = cas_cnt;
        while (!__sync_bool_compare_and_swap(&cas_cnt, o, o + add));
        while (__sync_lock_test_and_set(&lock, 1))
            ;
        plain += add;
        __sync_lock_release(&lock);
        __sync_add_and_fetch(&sum, i);
    }
    return 0;
}

int main(void)
{
    static long a[4] = { 10, 20, 30, 40 };
    long *p = a, *q;
    int i;
    pthread_t t1, t2;
    ops_sc(), ops_uc(), ops_s(), ops_us(), ops_i(), ops_u(), ops_l(), ops_ull();
    q = __sync_val_compare_and_swap(&p, a, a + 2);
    printf("ptr %d %d", (int)(q - a), (int)(p - a));
    q = __sync_lock_test_and_set(&p, a + 3);
    printf(" %d %d", (int)(q - a), (int)(p - a));
    i = __sync_bool_compare_and_swap(&p, a + 3, a + 1);
    printf(" %d %ld\n", i, *p);
    printf("evals %d\n", evals);
    pthread_create(&t1, 0, worker, (void *)1l);
    pthread_create(&t2, 0, worker, (void *)3l);
    pthread_join(t1, 0);
    pthread_join(t2, 0);
    printf("threads %ld %ld %ld %ld %d\n", cnt, cas_cnt, plain, sum, lock);
    return 0;
}
