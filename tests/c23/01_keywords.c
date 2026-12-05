/* C23 keywords: bool, true, false, nullptr, static_assert, alignas,
   alignof, thread_local, typeof_unqual, constexpr; __STDC_VERSION__ */
#include <stdio.h>

static_assert(__STDC_VERSION__ == 202311L);
static_assert(sizeof(bool) == 1, "with a message");
static_assert(true == 1 && false == 0);
static_assert(_Generic(true, bool: 1, default: 0));
static_assert(_Generic(false, bool: 1, default: 0));
static_assert(alignof(double) == _Alignof(double));

#if true && !false
static const char *pp_true = "true is 1 in #if";
#endif

alignas(32) static char aligned32[3];
extern thread_local int tls_counter; /* (pecc -run has no thread-local storage) */

struct st {
    static_assert(1); /* in a struct */
    int i;
};

static int typeof_unqual_test(const int ci)
{
    typeof(ci) a = 1;              /* const int */
    typeof_unqual(ci) b = 2;       /* int */
    const int arr[3] = {1, 2, 3};
    typeof_unqual(arr) carr;       /* int[3] */
    b = 3;
    carr[0] = 4;
    static_assert(_Generic(&a, const int *: 1, default: 0));
    static_assert(_Generic(&b, int *: 1, default: 0));
    static_assert(_Generic(&carr[0], int *: 1, default: 0));
    static_assert(sizeof carr == 3 * sizeof(int));
    return a + b + carr[0];
}

int main(void)
{
    bool b = 42;
    int *p = nullptr;
    static_assert(1); /* in a block */
    printf("%d %d %d %d\n", b, true, false, p == nullptr);
    printf("%s\n", pp_true);
    printf("%d\n", (int)((unsigned long)aligned32 % 32));
    printf("%d\n", typeof_unqual_test(0));
    printf("%zu %zu\n", alignof(char), alignof(struct st));
    return 0;
}
