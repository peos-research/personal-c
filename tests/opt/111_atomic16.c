/* 16-byte atomics (lock cmpxchg16b with CX16, x86-64-v2): load, store,
   exchange, compare_exchange and every fetch operation on unsigned and
   signed __int128 through __atomic_*, __atomic_*_n, stdatomic.h and
   __sync_*, and on a 16-byte struct through the generic __atomic_load,
   store, exchange and compare_exchange: the result and what memory holds
   after, carries and borrows across the halves, arguments evaluated once,
   a function of target("cx16"); then two threads adding across the
   halves with fetch_add and a compare_exchange loop. The expected output
   is gcc's (-mcx16, libatomic). */
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>

typedef unsigned __int128 u128;
typedef __int128 s128;
struct pair { long a, b; } __attribute__((aligned(16)));

static unsigned long long hash = 1469598103934665603ull;
static int evals;
#define ONCE(p) (evals++, (p))

static void mix(u128 v)
{
    hash = (hash ^ (unsigned long long)v) * 1099511628211ull;
    hash = (hash ^ (unsigned long long)(v >> 64)) * 1099511628211ull;
}

static void show(const char *what, u128 v)
{
    mix(v);
    printf("%s %016llx%016llx\n", what, (unsigned long long)(v >> 64), (unsigned long long)v);
}

#define W(hi, lo) ((u128)(hi) << 64 | (u128)(lo))

__attribute__((noinline)) static void unsigned_ops(u128 a, u128 v)
{
    u128 x = a, e, r;
    int ok;
    r = __atomic_load_n(ONCE(&x), __ATOMIC_SEQ_CST); mix(r);
    __atomic_store_n(ONCE(&x), v, __ATOMIC_RELEASE); mix(x);
    r = __atomic_exchange_n(ONCE(&x), a, __ATOMIC_ACQ_REL); mix(r), mix(x);
    e = v;
    ok = __atomic_compare_exchange_n(ONCE(&x), &e, v, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    mix(ok), mix(e), mix(x);
    ok = __atomic_compare_exchange_n(ONCE(&x), &e, v, 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED);
    while (!ok)
        ok = __atomic_compare_exchange_n(&x, &e, v, 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED);
    mix(ok), mix(e), mix(x);
    x = a;
    r = __atomic_fetch_add(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_fetch_sub(ONCE(&x), v + 1, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_fetch_or(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_fetch_and(ONCE(&x), ~W(3, 3), __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_fetch_xor(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_fetch_nand(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    x = a;
    r = __atomic_add_fetch(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_sub_fetch(ONCE(&x), v + 1, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_or_fetch(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_and_fetch(ONCE(&x), ~W(3, 3), __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_xor_fetch(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_nand_fetch(ONCE(&x), v, __ATOMIC_SEQ_CST); mix(r), mix(x);
}

__attribute__((noinline)) static void signed_ops(s128 a, s128 v)
{
    s128 x = a, r;
    r = __atomic_fetch_add(&x, v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    r = __atomic_sub_fetch(&x, v, __ATOMIC_SEQ_CST); mix(r), mix(x);
    printf("signed %d %d\n", x < 0, r == a);
}

__attribute__((noinline)) static void std_ops(u128 a, u128 v)
{
    static _Atomic u128 y;
    u128 e, r;
    int ok;
    atomic_init(&y, a);
    atomic_store(&y, v); mix(atomic_load(&y));
    r = atomic_exchange(&y, a); mix(r);
    e = v;
    ok = atomic_compare_exchange_strong(&y, &e, a + 1); mix(ok), mix(e);
    ok = atomic_compare_exchange_weak_explicit(&y, &e, a + 1, memory_order_acq_rel, memory_order_acquire);
    while (!ok)
        ok = atomic_compare_exchange_weak(&y, &e, a + 1);
    mix(ok), mix(e), mix(atomic_load_explicit(&y, memory_order_relaxed));
    r = atomic_fetch_add(&y, v); mix(r);
    r = atomic_fetch_sub_explicit(&y, a, memory_order_release); mix(r);
    r = atomic_fetch_or(&y, v); mix(r);
    r = atomic_fetch_and(&y, v); mix(r);
    r = atomic_fetch_xor(&y, a); mix(r), mix(atomic_load(&y));
}

__attribute__((noinline)) static void sync_ops(u128 a, u128 v)
{
    u128 x = a, r;
    int ok;
    r = __sync_fetch_and_add(&x, v); mix(r);
    r = __sync_sub_and_fetch(&x, v); mix(r);
    r = __sync_val_compare_and_swap(&x, a, v); mix(r), mix(x);
    ok = __sync_bool_compare_and_swap(&x, a, v); mix(ok);
    ok = __sync_bool_compare_and_swap(&x, v, a); mix(ok), mix(x);
    r = __sync_lock_test_and_set(&x, v); mix(r);
    __sync_lock_release(&x); mix(x);
}

__attribute__((noinline, target("cx16"))) static u128 attr_add(u128 *p, u128 v)
{
    return __atomic_add_fetch(p, v, __ATOMIC_SEQ_CST);
}

__attribute__((noinline)) static void struct_ops(void)
{
    static struct pair s;
    struct pair a = { 1, -2 }, b = { 0, 0 }, c = { 1, -2 }, d = { 3, 4 }, e = { 9, 9 };
    int ok;
    __atomic_store(&s, &a, __ATOMIC_SEQ_CST);
    __atomic_load(&s, &b, __ATOMIC_ACQUIRE);
    printf("struct %ld %ld", b.a, b.b);
    ok = __atomic_compare_exchange(&s, &c, &d, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    printf(" %d %ld %ld", ok, s.a, s.b);
    ok = __atomic_compare_exchange(&s, &e, &a, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    printf(" %d %ld %ld", ok, e.a, e.b);
    __atomic_exchange(&s, &a, &b, __ATOMIC_SEQ_CST);
    printf(" %ld %ld %ld %ld\n", b.a, b.b, s.a, s.b);
}

static u128 shared, cas_shared;

static void *worker(void *arg)
{
    u128 add = W(1, (unsigned long long)(long)arg << 60), o;
    int i;
    for (i = 0; i < 20000; i++) {
        __atomic_fetch_add(&shared, add, __ATOMIC_SEQ_CST);
        o = __atomic_load_n(&cas_shared, __ATOMIC_RELAXED);
        while (!__atomic_compare_exchange_n(&cas_shared, &o, o + add, 1, __ATOMIC_SEQ_CST, __ATOMIC_RELAXED))
            ;
    }
    return 0;
}

int main(void)
{
    static const u128 vals[] = {
        0, 1, ~(u128)0, W(0, ~0ull), W(1, 0), W(0x8000000000000000ull, 0),
        W(0x123456789abcdef0ull, 0xfedcba9876543210ull), W(~0ull, 1),
    };
    u128 x = W(0, ~0ull);
    pthread_t t1, t2;
    unsigned i, j;
    for (i = 0; i < sizeof vals / sizeof *vals; i++)
        for (j = 0; j < sizeof vals / sizeof *vals; j++) {
            unsigned_ops(vals[i], vals[j]);
            std_ops(vals[i], vals[j]);
            sync_ops(vals[i], vals[j]);
        }
    signed_ops(-5, 7);
    signed_ops(W(0, ~0ull), -(s128)W(1, 0));
    printf("evals %d\n", evals);
    show("attr", attr_add(&x, 1));
    show("after", x);
    struct_ops();
    pthread_create(&t1, 0, worker, (void *)1l);
    pthread_create(&t2, 0, worker, (void *)3l);
    pthread_join(t1, 0);
    pthread_join(t2, 0);
    show("threads", shared);
    show("threads cas", cas_shared);
    printf("hash %016llx\n", hash);
    return 0;
}
