/* What needs a deep value stack: a call with 1000 arguments, and an
   expression nested 1500 deep (each pending operand is one entry); the
   stack grows past its first 512 entries */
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

#define N1(e) (k + (e))
#define N10(e) N1(N1(N1(N1(N1(N1(N1(N1(N1(N1(e))))))))))
#define N100(e) N10(N10(N10(N10(N10(N10(N10(N10(N10(N10(e))))))))))
#define N500(e) N100(N100(N100(N100(N100(e)))))

int main(void)
{
    int k = 3;
    long nested = N500(N500(N500(1)));

    printf("sum %ld\n", sum(1000, A1000(k)));
    printf("nested %ld\n", nested);
    return 0;
}
