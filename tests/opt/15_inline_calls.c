/* OPTI_INLCALLS (pecc, phase TO): static { return e; } functions
   whose e calls other functions, expanded with -fopt-inline: the calls in
   the order the body makes them, after the arguments; noreturn calls
   (leaving by longjmp), recursion (own and mutual), calls through
   pointers, calls returning structs, a caller that is a leaf but for the
   expansion. The output is gcc's. */
#include <stdio.h>
#include <setjmp.h>

typedef __SIZE_TYPE__ pc_size;
static jmp_buf env;
static int logv[64], nlog;
static int calls;

int note(int x) { if (nlog < 64) logv[nlog++] = x; return x * 2 + 1; }
int twice(int x) { calls++; return 2 * x; }
__attribute__((noreturn)) void oob(const char *f, unsigned at, pc_size i, pc_size n)
{
    printf("  oob %s %u: %lu of %lu\n", f, at, (unsigned long)i, (unsigned long)n);
    longjmp(env, 1);
}
__attribute__((noreturn)) int die(int x) { printf("  die %d\n", x); longjmp(env, 2); }
struct pair { long a, b; };
struct pair mkpair(long a, long b) { struct pair p = { a, b }; calls++; return p; }
static const char pc_f0[] = "f.pc";

/* calls in order (each sequenced: the order is C's, not the compiler's) */
static int order(int a, int b) { return note(a) ? (note(b) > 3 ? note(a + b) : note(-b)) : 0; }
/* a check that leaves, the shape of hid's bit() */
static _Bool bit(const unsigned char *p, pc_size n, unsigned k)
{ return (*((pc_size)(k / 8) < n ? (void)0 : (void)oob(pc_f0, 116, k / 8, n), &p[k / 8])) & (1u << (k % 8)); }
static int bit2(const unsigned char *p, pc_size n, unsigned k)
{ return p[(pc_size)(k / 8) < n ? (pc_size)(k / 8) : (pc_size)(oob(pc_f0, 117, k / 8, n), 0)] >> (k % 8) & 1; }
/* a noreturn call as all of e's value */
static int must(int x) { return x > 0 ? x : die(x); }
/* own recursion: never expanded in itself */
static int fact(int n) { return n <= 1 ? 1 : n * fact(n - 1); }
/* mutual recursion */
static int odd(int n);
static int even(int n) { return n == 0 ? 1 : odd(n - 1); }
static int odd(int n) { return n == 0 ? 0 : even(n - 1); }
/* a call through a pointer, a struct return, a candidate in a candidate */
static int viaptr(int (*f)(int), int x) { return f(x) ? f(x + 1) * 3 : 0; }
static long sum(long a, long b) { return mkpair(a, b).a ? mkpair(b, a).a * 5 : 0; }
static int add1(int x) { return x + 1; }
static int addtw(int x) { return twice(x) + 1; }
static int nested(int x) { return add1(twice(add1(x))) ? order(x, 1) : 0; }
/* a global changed by the call, read before and after it */
static int g;
int bump(void) { return ++g; }
static int around(int x) { return (g * 100 + x) && bump() ? g * 10 + x : 0; }

/* a leaf but for the expansions: its locals may be in caller-saved
   registers only if pass 1 saw the calls */
int leafish(int a, int b, int c, int d, int e, int f, int h)
{
    int s1 = a + b, s2 = c * d, s3 = e - f, s4 = h ^ a, s5 = b | c, s6 = d & e;
    int s7 = s1 + s2, s8 = s3 * s4, s9 = s5 - s6, s10 = s7 ^ s8;
    return s1 + s2 + s3 + s4 + s5 + s6 + s7 + s8 + s9 + s10 + addtw(s9);
}

#define TRY(name, call) do { \
        printf("%s\n", name); \
        if (!setjmp(env)) { call; } else printf("  left\n"); \
    } while (0)

int main(void)
{
    unsigned char m[4] = { 0x5a, 0xc3, 0x01, 0x80 };
    int i, x = 3;

    i = order(x, x + 1);
    x++;
    printf("order %d", i);
    for (i = 0; i < nlog; i++)
        printf(" %d", logv[i]);
    printf(" x %d\n", x);
    for (i = 0; i < 36; i += 5)
        TRY("bit", printf("  %d\n", bit(m, 4, i)));
    for (i = 0; i < 36; i += 5)
        TRY("bit2", printf("  %d\n", bit2(m, 4, i)));
    for (i = 2; i > -2; i--)
        TRY("must", printf("  %d\n", must(i + 1) ? must(i) : 0));
    printf("fact %d %d\n", fact(5), fact(10));
    printf("even %d %d %d\n", even(4), even(7), odd(9));
    x = viaptr(twice, 4);
    printf("viaptr %d", x);
    x = viaptr(add1, 9);
    printf(" %d calls %d\n", x, calls);
    long l = sum(7, 11);
    printf("sum %ld calls %d\n", l, calls);
    x = nested(5);
    printf("nested %d calls %d nlog %d\n", x, calls, nlog);
    g = 4;
    x = around(1);
    printf("around %d g %d\n", x, g);
    x = around(around(2));
    printf("around2 %d g %d\n", x, g);
    printf("leafish %d %d\n", leafish(1, 2, 3, 4, 5, 6, 7), leafish(-9, 8, -7, 6, -5, 4, -3));
    return 0;
}
