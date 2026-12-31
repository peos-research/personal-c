/* What needs a deep value stack: a call with 1000 arguments (the stack
   grows past its first 512 entries; in just_full, the first to do it, when
   i, its last entry, is doubled for ++), and an expression nested 300 deep
   (each pending operand is one entry). 18_errors has one nested deeper than
   stack_check allows */
#include <stdarg.h>
#include <stdio.h>

static long sum(int n, ...)
{
    va_list ap;
    long s = 0;

    va_start(ap, n);
    for (int i = 0; i < n; i++)
        s += va_arg(ap, int) * (long)(i + 1);
    va_end(ap);
    return s;
}

#define A10(x) x, x, x, x, x, x, x, x, x, x
#define A100(x) A10(x), A10(x), A10(x), A10(x), A10(x), A10(x), A10(x), A10(x), A10(x), A10(x)
#define A1000(x) A100(x), A100(x), A100(x), A100(x), A100(x), A100(x), A100(x), A100(x), A100(x), A100(x)

static void just_full(void)
{
    int i = 5;
    printf("full %ld\n", sum(508, A100(1), A100(1), A100(1), A100(1), A100(1), 1, 1, 1, 1, 1, 1, 1, i++));
    printf("after %d\n", i);
}

#define N1(e) (k + (e))
#define N10(e) N1(N1(N1(N1(N1(N1(N1(N1(N1(N1(e))))))))))
#define N100(e) N10(N10(N10(N10(N10(N10(N10(N10(N10(N10(e))))))))))
#define N300(e) N100(N100(N100(e)))

int main(void)
{
    int k = 3;
    long nested = N300(1);

    just_full();
    printf("sum %ld\n", sum(1000, A1000(k)));
    printf("nested %ld\n", nested);
    return 0;
}
