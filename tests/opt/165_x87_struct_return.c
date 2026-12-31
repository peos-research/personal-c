/* Structs and unions of one long double, returned in st0: the caller stored
   it with a copy (fld %st(0); fstpt) and left the value itself on the x87's
   stack (unary dropped it with vtop--, not vpop). Seven such calls went well,
   after the eighth every long double was a NaN. Returned, passed on, as a
   member, dropped, through a pointer, from a nested call. Checks itself. */
#include <stdio.h>

#define NI __attribute__((noinline))
typedef long double ld;
struct one { ld v; };
struct in { struct { ld v[1]; } s; };
union either { ld v; long n; };

NI static struct one make(int k) { struct one s = { k + 0.5L }; return s; }
NI static struct in inner(int k) { struct in s; s.s.v[0] = k * 2; return s; }
NI static union either either(int k) { union either u; u.v = k - 1; return u; }
NI static struct one add(struct one a, struct one b) { a.v += b.v; return a; }
NI static struct one through(struct one (*f)(int), int k) { return f(k); }
NI static ld plain(ld x) { return x + 1; }

int main(void)
{
    volatile int from = 0;
    ld sum = 0;
    int i;

    for (i = from; i < 40; i++) {
        struct one a = make(i), b;
        b = add(a, make(1));
        sum += b.v + inner(i).s.v[0] + either(i).v;
        make(i);
        (void)add(b, a);
        sum += through(make, i).v * plain(i);
    }
    printf("sum %g\n", (double)sum);
    printf("after %g %g\n", (double)(sum / 4 + plain(sum) * 2), (double)plain(from));
    return 0;
}
