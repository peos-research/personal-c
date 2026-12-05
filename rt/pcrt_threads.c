/* Personal C's threads, locks and shared blocks (PERSONALC.md 4.6,
 * 5.7): an object of its own in pcrt.a, so a program without them takes
 * none of it. A futex lock and condition variable over C11's atomics,
 * which
 * ThreadSanitizer sees as synchronization, and pthreads. The shared
 * blocks' counts are the same on both: the compiler's __atomic built-ins
 * (the OS's headers have no stdatomic.h; on Linux it gives pecc their _n
 * forms). */
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "pcrt.h"

#include <limits.h>
#include <linux/futex.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

#ifdef PC_RT_COUNT
/* the tests' build only: the next n pc_spawn calls give NULL, as when no
 * thread can start, so the release of what they were given is seen */
static int fail_next;

void pc_spawn_fail_next(int n)
{
    __atomic_store_n(&fail_next, n, __ATOMIC_RELAXED);
}

static int spawn_fails(void)
{
    int n = __atomic_load_n(&fail_next, __ATOMIC_RELAXED);
    while (n > 0)
        if (__atomic_compare_exchange_n(&fail_next, &n, n - 1, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED))
            return 1;
    return 0;
}
#else
#define spawn_fails() 0
#endif


/* ---- Linux: futexes ------------------------------------------------------------------- */

#define SPINS 100

/* a word as C11's atomic of it (the same layout) */
#define A(p) ((_Atomic unsigned int *)(p))

static void futex_wait(unsigned int *word, unsigned int expected)
{
    syscall(SYS_futex, word, FUTEX_WAIT_PRIVATE, expected, NULL, NULL, 0);
}

static void futex_wake(unsigned int *word, int count)
{
    syscall(SYS_futex, word, FUTEX_WAKE_PRIVATE, count, NULL, NULL, 0);
}

static inline void relax(void)
{
#if defined(__x86_64__)
    __asm__ volatile("pause");
#endif
}

static int mutex_trylock(pc_mutex *m)
{
    unsigned int zero = 0;
    return atomic_compare_exchange_strong_explicit(A(&m->word), &zero, 1, memory_order_acquire,
                                                   memory_order_relaxed);
}

/* The lock again as contended (2), whatever it was: a woken waiter's, and
 * a waiter's after its spins. */
static void mutex_lock_contended(pc_mutex *m)
{
    while (atomic_exchange_explicit(A(&m->word), 2, memory_order_acquire) != 0)
        futex_wait(&m->word, 2);
}

/* Drepper's ("Futexes Are Tricky", mutex 3): 0
 * unlocked, 1 locked, 2 locked with waiters perhaps. A thread that finds
 * it locked spins a little, then marks it 2 and sleeps on it; unlock wakes
 * one only when it was 2. */
void pc_mutex_lock(pc_mutex *m)
{
    if (mutex_trylock(m))
        return;
    for (int i = 0; i < SPINS; i++) {
        relax();
        if (atomic_load_explicit(A(&m->word), memory_order_relaxed) == 0 && mutex_trylock(m))
            return;
    }
    mutex_lock_contended(m);
}

void pc_mutex_unlock(pc_mutex *m)
{
    if (atomic_exchange_explicit(A(&m->word), 0, memory_order_release) == 2)
        futex_wake(&m->word, 1);
}

/* A sequence number with a count of waiters: a waiter
 * notes the number, lets the lock go and sleeps while it is unchanged;
 * signal and broadcast bump it and wake one or all, a system call only
 * while someone waits (sequentially consistent against the bump). A woken
 * waiter takes the lock as contended: others may sleep on it too. */
void pc_cond_wait(pc_cond *c, pc_mutex *m)
{
    atomic_fetch_add_explicit(A(&c->waiters), 1, memory_order_seq_cst);
    unsigned int seq = atomic_load_explicit(A(&c->seq), memory_order_seq_cst);
    pc_mutex_unlock(m);
    futex_wait(&c->seq, seq);
    atomic_fetch_sub_explicit(A(&c->waiters), 1, memory_order_relaxed);
    mutex_lock_contended(m);
}

static void cond_wake(pc_cond *c, int count)
{
    atomic_fetch_add_explicit(A(&c->seq), 1, memory_order_seq_cst);
    if (atomic_load_explicit(A(&c->waiters), memory_order_seq_cst))
        futex_wake(&c->seq, count);
}

void pc_cond_signal(pc_cond *c)
{
    cond_wake(c, 1);
}

void pc_cond_broadcast(pc_cond *c)
{
    cond_wake(c, INT_MAX);
}

/* ---- Linux: pthreads ------------------------------------------------------------------ */

struct pc_thread {
    pthread_t id;
    int (*fn)(void *);
    void *arg;
    int code;           /* fn's return, read after the join */
};

static void *thread_main(void *p)
{
    pc_thread *t = p;
    t->code = t->fn(t->arg);
    return NULL;
}

pc_thread *pc_spawn(int (*fn)(void *), void *arg)
{
    if (spawn_fails())
        return NULL;
    pc_thread *t = malloc(sizeof *t);
    if (!t)
        return NULL;
    t->fn = fn;
    t->arg = arg;
    t->code = 0;
    if (pthread_create(&t->id, NULL, thread_main, t) != 0) {
        free(t);
        return NULL;
    }
    return t;
}

int pc_join(pc_thread *t)
{
    pthread_join(t->id, NULL);
    int code = t->code;
    free(t);
    return code;
}


/* ---- shared blocks (both) ------------------------------------------------------------- */

/* The count in front of the object, the header as long as the object's
 * alignment allows (pc_alloc's memory is aligned for any object). */
#define HEAD (_Alignof(max_align_t) > sizeof(pc_size) ? _Alignof(max_align_t) : sizeof(pc_size))
/* past it a count is a failed check, as Rust's Arc: every owner holds at
 * least a pointer, so a real program never comes near */
#define COUNT_MAX ((pc_size)-1 / 2)

static pc_size *count_of(void *obj)
{
    return (pc_size *)((char *)obj - HEAD);
}

void *pc_share(const void *obj, pc_size size)
{
    if (size > (pc_size)-1 - HEAD)
        return NULL;
    char *block = pc_alloc(HEAD + size, 1);
    if (!block)
        return NULL;
    *(pc_size *)block = 1;  /* seen by other threads only through what publishes the pointer */
    if (size)
        memcpy(block + HEAD, obj, size);
    return block + HEAD;
}

void pc_share_add(void *obj)
{
    pc_size old = __atomic_fetch_add(count_of(obj), 1, __ATOMIC_RELAXED);
    if (old > COUNT_MAX)
        pc_fail(__FILE__, __LINE__ << 12, "shared count overflow", old, COUNT_MAX);
}

/* release on the decrement, so every owner's use comes before the last
 * one's drop; acquire before the drop (a load, not a fence: ThreadSanitizer
 * does not see fences) */
int pc_share_release(void *obj)
{
    pc_size *count = count_of(obj);
    if (__atomic_fetch_sub(count, 1, __ATOMIC_RELEASE) != 1)
        return 0;
    (void)__atomic_load_n(count, __ATOMIC_ACQUIRE);
    return 1;
}

void pc_share_free(void *obj)
{
    pc_free(count_of(obj));
}
