/* C23 functions: f(...) without named parameters, va_start(ap), unnamed
   parameters in definitions, () meaning (void), __func__ a const array */
#include <stdio.h>
#include <stdarg.h>

static int sum(...)
{
    va_list ap;
    int n, s = 0;
    va_start(ap);
    n = va_arg(ap, int);
    while (n--)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}

static double avg(int n, ...)
{
    va_list ap;
    double s = 0;
    va_start(ap, n); /* the second argument is still accepted */
    for (int i = 0; i < n; i++)
        s += va_arg(ap, double);
    va_end(ap);
    return s / n;
}

static int second(int, int b, int) { return b; }

static int noargs() { return 7; }

int main(void)
{
    int (*fp)(void) = noargs; /* () is (void) */
    static_assert(_Generic(&noargs, int (*)(void): 1, default: 0));
    static_assert(_Generic(__func__, const char *: 1, default: 0));
    printf("%d %d\n", sum(3, 1, 2, 3), sum(0));
    printf("%g\n", avg(4, 1.0, 2.0, 3.0, 4.0));
    printf("%d %d %s %zu\n", second(1, 2, 3), fp(), __func__, sizeof __func__);
    return 0;
}
