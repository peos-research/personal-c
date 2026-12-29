/* stdatomic.h's macros keep their own names apart from the caller's: a
   caller's ptr, tmp, val or __desired as an argument is the caller's (QuickJS's
   Atomics.store, load, exchange and compareExchange pass such names) */
#include <stdatomic.h>
#include <stdbool.h>
#include <stdio.h>

int main(void)
{
    _Atomic int cell = 1, other = 7;
    _Atomic int *ptr = &cell;
    int tmp = 5, val = 9, __desired = 11, __val = 13, expected;

    atomic_store(ptr, tmp);
    printf("store tmp: %d\n", atomic_load(&cell));
    atomic_store_explicit(&cell, val, memory_order_release);
    printf("store val: %d\n", atomic_load_explicit(ptr, memory_order_acquire));
    printf("exchange tmp: %d", atomic_exchange(ptr, tmp));
    printf(" now %d\n", cell);
    printf("exchange val: %d", atomic_exchange_explicit(&cell, val, memory_order_acq_rel));
    printf(" now %d\n", cell);
    expected = 9;
    printf("cas strong tmp: %d", atomic_compare_exchange_strong(ptr, &expected, tmp));
    printf(" now %d expected %d\n", cell, expected);
    expected = 1;
    printf("cas strong miss: %d", atomic_compare_exchange_strong(ptr, &expected, val));
    printf(" now %d expected %d\n", cell, expected);
    expected = 5;
    while (!atomic_compare_exchange_weak(ptr, &expected, val + tmp))
        ;
    printf("cas weak: now %d\n", cell);
    expected = 14;
    printf("cas weak explicit: %d", atomic_compare_exchange_weak_explicit(&cell, &expected, __desired,
                                                                       memory_order_seq_cst, memory_order_relaxed));
    printf(" now %d\n", cell);
    expected = 11;
    printf("__atomic_compare_exchange_n: %d", __atomic_compare_exchange_n(&cell, &expected, __desired + 1, false,
                                                                          __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST));
    printf(" now %d\n", cell);
    __atomic_store_n(&cell, __val, __ATOMIC_SEQ_CST);
    printf("__atomic_load_n: %d\n", __atomic_load_n(&cell, __ATOMIC_SEQ_CST));
    ptr = &other;
    printf("other: %d cell %d\n", atomic_load(ptr), atomic_load(&cell));
    return 0;
}
