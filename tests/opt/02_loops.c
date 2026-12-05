/* Loops tested at the bottom (-fopt-loops):
   for and while with continue and break, how often the condition and the
   increment run, labels and goto into and out of loops, case labels inside
   loops (Duff's device), declarations in the for-init and their scope, tags
   and enumerators declared in the condition, increment or body, VLAs and
   cleanups in loop bodies, statement expressions and nested loops in the
   increment and the condition, macros and __LINE__ in them, unreachable
   loops, constant conditions and values left on pecc's value stack by a
   statement expression. The expected output is gcc's. */
#include <stdio.h>
#include <stddef.h>

static int nc, ni;              /* condition and increment evaluations */
static int cond(int v) { nc++; return v; }
static void incr(void) { ni++; }

static int sum(const int *a, int n)
{
    int s = 0, i;
    for (i = 0; i < n; i++)
        s += a[i];
    return s;
}

static int wsum(const int *a, int n)
{
    int s = 0;
    while (n--)
        s += *a++;
    return s;
}

static int counts(void)
{
    int i, k = 0;

    nc = ni = 0;
    for (i = 0; cond(i < 5); incr(), i++)
        k += i;
    printf("for %d: cond %d incr %d\n", k, nc, ni);

    nc = ni = 0;
    for (i = 0; cond(i < 10); incr(), i++) {
        if (i & 1)
            continue;
        if (i == 6)
            break;
        k += i;
    }
    printf("for continue/break %d %d: cond %d incr %d\n", k, i, nc, ni);

    nc = 0, i = 0;
    while (cond(i < 7)) {
        if (++i == 2)
            continue;
        if (i == 5)
            break;
        k += i;
    }
    printf("while continue/break %d %d: cond %d\n", k, i, nc);

    nc = 0, i = 0;
    do {
        if (++i == 2)
            continue;
        k += i;
    } while (cond(i < 4));
    printf("do %d %d: cond %d\n", k, i, nc);

    nc = ni = 0;
    for (i = 0; cond(i < 0); incr())
        k = -1;
    while (cond(0 > i))
        k = -2;
    printf("never %d: cond %d incr %d\n", k, nc, ni);

    for (i = 0; i < 4; i++)
        ;
    while (i--)
        ;
    printf("empty bodies %d\n", i);
    return k;
}

static int nested(void)
{
    int i, j, k = 0, n;

    for (i = 0; i < 4; i++)
        for (j = 0; j < i; j++) {
            if (j == 2)
                continue;
            k += i * 10 + j;
        }
    printf("nested %d\n", k);

    /* loops and statement expressions in the increment and condition */
    k = 0;
    for (i = 0; i < 3; ({ for (j = 0; j < 2; j++) k++; i++; }))
        k *= 2;
    printf("loop in incr %d %d\n", k, i);

    i = 0;
    while (({ int t = 0, q = 0; while (q < i) t += q++; t < 20; }))
        i++;
    printf("loop in cond %d\n", i);

    n = 0;
    for (i = 0; ({ int t = i * i; t < 50; }); i += ({ int s = 1; for (int q = 0; q < 2; q++) s++; s; }))
        n++;
    printf("stmt exprs %d %d\n", n, i);

    /* comma operators */
    for (i = 0, j = 10, n = 0; (void)n, i < j; i++, j--)
        n += j - i;
    printf("comma %d %d %d\n", i, j, n);
    return k;
}

static int jumps(int x)
{
    int i = 7, k = 0, n;

    /* goto into a loop body and out of it */
    goto in;
    for (i = 0; i < 5; i++) {
        k += 100;
    in:
        k += i;
        if (k > 40)
            goto out;
    }
out:
    printf("goto in/out %d %d\n", k, i);

    /* goto back to before the loop from inside */
    n = 0;
again:
    for (i = 0; i < 3; i++)
        if (n++ == 1)
            goto again;
    printf("goto again %d %d\n", n, i);

    /* case labels inside loops: Duff's device, with do, while and for */
    for (n = 0; n < 9; n++) {
        int c = n, s = 0, m = n;
        switch (m % 4) {
        case 0: do { s++;
        case 3:      s++;
        case 2:      s++;
        case 1:      s++;
                } while ((c -= 4) > 0);
        }
        k += s;
        c = n, s = 0;
        switch (c % 3) {
        case 0:
            while (c > 0) {
                s += 2;
        case 2:
                s += 3;
        case 1:
                s += 5;
                c -= 3;
            }
        }
        k += s;
        i = 0, s = 0;
        switch (n % 3) {
        case 1:
            for (i = 1; i < n; i += 2) {
                s += i;
        case 2:
                s += 100;
            }
            break;
        default:
            s = -1;
        }
        k += s + i;
    }
    printf("case in loops %d\n", k);

    /* switch in a loop: break leaves the switch, continue the iteration */
    for (i = 0, n = 0; i < 6; i++) {
        switch (i) {
        case 1:
            continue;
        case 2:
            break;
        default:
            n += i;
        }
        n += 10;
    }
    printf("switch in loop %d\n", n);

    /* a switch whose body begins with a loop */
    n = 0, i = 0;
    switch (x) while (i < 3) {
    case 1:
        n += 1;
    case 2:
        n += 2;
        i++;
    }
    printf("switch body loop %d %d\n", n, i);
    return k;
}

struct node { struct node *next; int v; };
enum { A = 3 };
typedef int T;

static void scopes(void)
{
    int i = 100, k = 0;
    struct node n3 = { 0, 3 }, n2 = { &n3, 2 }, n1 = { &n2, 1 };
    void *p;

    for (int i = 0; i < 3; i++)
        k += i;
    printf("for-init scope %d %d\n", k, i);

    for (int i = 0, j = 5; i < j; i++, j--) {
        int i = 50;
        k += i + j;
    }
    printf("shadowed %d\n", k);

    /* a visible tag in the condition and increment */
    k = 0;
    for (p = &n1; p; p = ((struct node *)p)->next)
        k = k * 10 + ((struct node *)p)->v;
    printf("tags %d\n", k);

    /* a tag declared in the condition, seen by the body and the increment */
    k = 0;
    for (i = 0; i < (int)sizeof(struct S { int a[3]; }); i += (int)sizeof(struct S)) {
        struct S s = { { i, 1, 2 } };
        k += s.a[0] + s.a[1];
    }
    printf("tag in cond %d\n", k);

    /* an enumerator declared in the increment, seen by the body */
    k = 0;
    for (i = 0; i < 9; i += sizeof(enum { B = 2 }) / sizeof(int) + B)
        k += B;
    printf("enum in incr %d %d\n", k, i);

    /* a body that declares a name the condition uses: the body's A is not
       the condition's */
    i = 0;
    while (i < A)
        i += sizeof(enum { A = 100 }) ? 1 : 0;
    printf("enum in body %d\n", i);
    for (i = 0; i < (T)4; i++)
        (void)sizeof(struct node { char c; });
    printf("tag in body %d %d\n", i, (int)sizeof(struct node));
}

static void cleanup_fn(int *p)
{
    printf("[%d]", *p);
}

static void vlas(void)
{
    int i, j, k = 0, r = 0;

    for (i = 1; i < 6; i++) {
        int v[i];
        for (j = 0; j < i; j++)
            v[j] = j * i;
        if (i == 2)
            continue;
        if (i == 5)
            break;
        k += v[i - 1];
    }
    printf("vla %d\n", k);

    /* the stack comes back each iteration, continue and break included */
    for (i = 0; i < 100000; i++) {
        char big[1000 + (i & 7)];
        big[i & 7] = (char)i;
        r += big[i & 7] & 1;
        if (i & 1)
            continue;
        r++;
    }
    printf("vla stack %d\n", r);

    i = 0;
    while (i < 50000) {
        int w[2000 + (i & 3)];
        w[0] = i++;
        if (w[0] & 1)
            continue;
    }
    printf("vla while %d\n", i);

    for (i = 0; i < 4; i++) {
        int c __attribute__((cleanup(cleanup_fn))) = i;
        if (i == 1)
            continue;
        if (i == 3)
            break;
    }
    printf(" cleanups\n");
}

#define UPTO(n) i < (n); i++
#define STEP i++, k++

static void tokens(void)
{
    int i, k = 0, l = 0;
    const wchar_t *w;

    for (i = 0; UPTO(4))
        k += i;
    printf("macro header %d\n", k);
    for (i = 0; i < 3; STEP)
        ;
    printf("macro incr %d\n", k);
    for (i = 0; i < 2; i++, l = __LINE__)
        ;
    printf("line %d\n", l - __LINE__);
    k = 0;
    for (w = L"a" "\xe9" "b"; *w; w++)
        k = k * 7 + (int)*w;
    printf("wide %d\n", k);
    k = 0;
    for (i = 0; i < (int)(sizeof(L"a" "\xe9") / sizeof(wchar_t)); i++)
        k += (L"a" "\xe9")[i];
    printf("wide cond %d\n", k);
    k = 0;
    for (i = 0; "abc"[i]; i++)
        k += "abc" "de"[i];
    printf("string cond %d\n", k);
}

static int dead(int x)
{
    int i = 0, k = 0;

    if (x)
        goto in;
    return -1;
    for (i = 0; i < 3; i++) {
    in:
        k += 10;
    }
    while (k < 100) {
        k += 7;
    }
    return k + i;
}

static void constants(void)
{
    int i = 0, k = 0;

    for (;;) {
        if (++i == 4)
            break;
    }
    printf("for(;;) %d\n", i);
    for (;; i++)
        if (i > 9)
            break;
    printf("for(;;i++) %d\n", i);
    while (1) {
        if (--i < 3)
            break;
    }
    printf("while(1) %d\n", i);
    while (0)
        k = -1;
    for (; 0;)
        k = -2;
    for (i = 0; 0; i++)
        k = -3;
    for (i = 0; 1; i++)
        if (i == 5)
            break;
    printf("zero %d %d\n", k, i);
    k = 0;
    while (sizeof(int) == 4) {
        if (++k > 5)
            break;
    }
    while (sizeof(int) == 3)
        k = 100;
    for (i = 0; A == 3; i++)
        if (i == 3)
            break;
    for (; A == 4; i++)
        k = 200;
    printf("folded %d %d\n", k, i);
}

/* a statement expression whose earlier statement leaves a value on pecc's
   value stack (the jumps of && and ||, the flags of <) before a loop: the
   loop must not take that value's code into its body */
static int stacked_and(int a, int b, int c)
{
    int d = 0;
    return ({ a && b; while (c > 0) { d += 10; c--; } d + 1; });
}

static int stacked_or(int a, int b, int c)
{
    int d = 0;
    return ({ a || b; for (; c > 0; c--) d += 10; d + 1; });
}

static int stacked_lt(int a, int c)
{
    int d = 0;
    return ({ a < 3; while (c-- > 0) d += 10; d + 1; });
}

static void stacked(void)
{
    printf("stacked && %d %d %d %d\n", stacked_and(0, 1, 0), stacked_and(1, 1, 0),
           stacked_and(0, 0, 2), stacked_and(1, 1, 2));
    printf("stacked || %d %d %d %d\n", stacked_or(0, 0, 0), stacked_or(1, 1, 0),
           stacked_or(0, 0, 2), stacked_or(1, 0, 2));
    printf("stacked < %d %d %d %d\n", stacked_lt(0, 0), stacked_lt(5, 0),
           stacked_lt(0, 2), stacked_lt(5, 2));
}

static void edges(void)
{
    unsigned u;
    signed char c;
    volatile int v;
    int n = 0;
    long long ll;

    for (u = 3; u-- > 0;)
        n++;
    printf("unsigned %d %u\n", n, u);
    for (c = 120, n = 0; c > 0; c++)
        n++;
    printf("char %d %d\n", n, c);
    for (v = 0, n = 0; v < 5; v++)
        n += v;
    printf("volatile %d %d\n", n, v);
    for (ll = 0x100000000LL, n = 0; ll < 0x100000005LL; ll++)
        n++;
    printf("long long %d\n", n);
    for (u = 0xfffffffe, n = 0; u != 1; u++)
        n++;
    printf("wrap %d\n", n);
}

int main(void)
{
    int a[10], i;

    for (i = 0; i < 10; i++)
        a[i] = i * 3;
    printf("sum %d %d\n", sum(a, 10), wsum(a, 10));
    printf("counts %d\n", counts());
    printf("nested %d\n", nested());
    i = jumps(1);
    printf("jumps %d %d\n", i, jumps(2));
    scopes();
    vlas();
    tokens();
    printf("dead %d %d\n", dead(1), dead(0));
    constants();
    edges();
    stacked();
    return 0;
}
