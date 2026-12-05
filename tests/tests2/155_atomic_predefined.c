/* gcc's and clang's predefined __ATOMIC_* orders and the __atomic_*_n
   builtins and fences, without <stdatomic.h> (outside code builds so) */
#include <stdio.h>

#if !defined __ATOMIC_RELAXED || !defined __ATOMIC_CONSUME || !defined __ATOMIC_ACQUIRE \
    || !defined __ATOMIC_RELEASE || !defined __ATOMIC_ACQ_REL || !defined __ATOMIC_SEQ_CST
#error "an __ATOMIC_ order is not predefined"
#endif

struct thread { unsigned state; };
static int counter;
static long counts[2];

int main(void)
{
    struct thread t = { 0 };
    unsigned expected = 0;
    int won = __atomic_compare_exchange_n(&t.state, &expected, 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    expected = 0;
    int lost = __atomic_compare_exchange_n(&t.state, &expected, 2, 1, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE);
    printf("orders %d %d %d %d %d %d\n", __ATOMIC_RELAXED, __ATOMIC_CONSUME, __ATOMIC_ACQUIRE,
           __ATOMIC_RELEASE, __ATOMIC_ACQ_REL, __ATOMIC_SEQ_CST);
    printf("cas won %d lost %d expected %u state %u\n", won, lost, expected, t.state);

    const volatile unsigned *cp = &t.state;
    printf("load through const volatile %u\n", __atomic_load_n(cp, __ATOMIC_SEQ_CST));

    /* pointer and value worked out once each */
    int i = 0, *p = &counter;
    __atomic_store_n(p++, i++ + 41, __ATOMIC_RELEASE);
    printf("store %d steps %d %d\n", counter, i, (int)(p - &counter));
    long *lp = counts;
    long old = __atomic_exchange_n(lp++, 7L, __ATOMIC_SEQ_CST);
    printf("exchange old %ld new %ld steps %d\n", old, counts[0], (int)(lp - counts));
    printf("load %d\n", __atomic_load_n(&counter, __ATOMIC_RELAXED));

    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    printf("fences\n");
    return 0;
}
