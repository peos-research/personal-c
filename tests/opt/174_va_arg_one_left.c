/* va_arg of a struct that needs two xmm registers with one left: it is on the
   stack, and the next double is in the register that was left (__va_arg took
   it for the struct, lib/va_list.c: the double was read from the stack).
   Found by peccfuzz (igen 530255) */
#include <stdarg.h>
#include <stdio.h>

struct pair { double a; float b, c; };
struct three { float a, b, c; };

__attribute__((noinline)) static void f(struct pair s, const char *kinds, ...)
{
    va_list l;
    va_start(l, kinds);
    printf("%d %d %d:", (int)s.a, (int)s.b, (int)s.c);
    for (; *kinds; kinds++)
        if (*kinds == 's') {
            struct three t = va_arg(l, struct three);
            printf(" (%d %d %d)", (int)t.a, (int)t.b, (int)t.c);
        } else if (*kinds == 'd')
            printf(" %d", (int)va_arg(l, double));
        else
            printf(" i%d", va_arg(l, int));
    va_end(l);
    printf("\n");
}

int main(void)
{
    struct pair s = { 1, 2, 3 };
    struct three t = { 4, 5, 6 }, u = { 7, 8, 9 };
    f(s, "ssd", t, u, 10.0);
    f(s, "ssds", t, u, 10.0, t);
    f(s, "ssdsd", t, u, 10.0, t, 11.0);
    f(s, "ssdsisidd", t, u, 10.0, t, 12, u, 13, 11.0, 14.0);
    f(s, "dddddsdsd", 1.0, 2.0, 3.0, 4.0, 5.0, t, 6.0, u, 7.0);
    return 0;
}
