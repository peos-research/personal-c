/* Loops tested at the bottom (-fopt-loops),
   cases from the review (TO.7.1): an unprefixed string literal right after
   the body joined to a wide one (the token after the body is held while
   the increment and condition are parsed, its source must stay), names the
   body shadows (typedef, tag, enumerator, _Generic), break, continue and
   goto in statement expressions of the condition and increment, goto and
   case labels into loops that have code before them (so they are tested at
   the bottom), loops in statement expressions as operands and arguments,
   cleanups in the for-init and the body. The expected output is gcc's. */
#include <stdio.h>
#include <wchar.h>

typedef int T;
struct S { int a; };
enum { K = 3 };

static int calls;
static int f(int v) { calls++; return v; }
static volatile int one = 1;
static void cl(int *p) { printf("cleanup %d\n", *p); }
static int add3(int a, int b, int c) { return a * 100 + b * 10 + c; }

static void strings(void)
{
    int i = 0;
    const wchar_t *w = ({ while (i < 3) i++; "\xe9" L"b"; });
    printf("while: %d %d %d %d\n", i, (int)w[0], (int)w[1], (int)wcslen(w));
    i = 0;
    w = ({ for (int k = 0; k < 2; k++) i++; "\xe9\x41" L"z"; });
    printf("for: %d %d %d %d\n", i, (int)w[0], (int)w[1], (int)wcslen(w));
    i = 0;
    w = ({ for (int k = 0; k < 2; ) i++, k++; "\xe9" "\x42" L"y"; });
    printf("for no incr: %d %d %d %d\n", i, (int)w[0], (int)w[1], (int)wcslen(w));
}

static void shadows(void)
{
    int i, n = 0;

    for (i = 0; i < (int)sizeof(T); i++) {
        typedef char T[100];
        T x;
        x[0] = 1;
        n += x[0];
    }
    printf("typedef %d %d\n", i, n);
    i = 0;
    while (i < (int)sizeof(struct S)) {
        struct S { char b[50]; } s;
        s.b[0] = 1;
        i += s.b[0];
    }
    printf("tag %d\n", i);
    i = 0;
    while (i < K) {
        enum { K = 100 };
        i++;
        if (i > K)
            break;
    }
    printf("enum %d\n", i);
    i = 0;
    while (i < (int)sizeof(struct S))
        i += (int)sizeof(struct S { char c[7]; });
    printf("tag in the body %d\n", i);
    for (i = 0; _Generic((T)0, int: i < 2, default: i < 50); i++) {
        typedef double T;
        T d = 1;
        n += (int)d;
    }
    printf("generic %d %d\n", i, n);
}

static void jumps(void)
{
    int i, n = 0;

    for (int o = 0; o < 3; o++) {
        int j = 0;
        while (({ if (j == 2 && o == 1) break; j < 4; }))
            j++, n++;
        n += 100;
    }
    printf("break in the condition %d\n", n);
    n = 0;
    for (int o = 0; o < 3; o++) {
        for (int j = 0; j < 4; ({ if (j == 2 && o == 1) goto out; j++; }))
            n++;
        n += 100;
    out:;
    }
    printf("goto in the increment %d\n", n);
    n = 0;
    for (int o = 0; o < 4; o++) {
        int j = 0;
        while (({ if (o == 2) continue; j < 2; }))
            j++, n++;
        n += 100;
    }
    printf("continue in the condition %d\n", n);
    n = 0, i = 0;
again:
    n++;
    while (({ if (i == 2) { i++; goto again; } i < 5; }))
        i++;
    printf("goto back from the condition %d %d\n", i, n);

    calls = 0, i = 10, n = 0;
    if (one)
        goto in;
    while (f(i < 13)) {
        n++;
    in:
        i++;
    }
    printf("goto into while %d %d %d\n", i, n, calls);
    calls = 0, i = 10, n = 0;
    if (one)
        goto in2;
    for (; f(i < 13); i++) {
        n++;
    in2:
        n += 10;
    }
    printf("goto into for %d %d %d\n", i, n, calls);
    calls = 0, i = 20;
    if (one)
        goto in3;
    for (i = 0; f(0); i++) {
    in3:
        n++;
        continue;
    }
    printf("goto into for, continue %d %d %d\n", i, n, calls);

    calls = 0, n = 0;
    for (int v = 0; v < 4; v++) {
        i = 0;
        switch (v) {
        case 3:
            n += 5;
            while (f(i < 2)) {
            case 1: n += 1;
            case 2: n += 10;
                i++;
            }
        default:
            n += 1000;
        }
    }
    printf("switch into while %d %d\n", n, calls);
}

static void operands(void)
{
    int i, n, x = 4;
    int a[5] = {0};
    long long ll = 1LL << 40;
    double d = 1.5;

    n = add3(x, ({ int s = 0; for (i = 0; i < 3; i++) s += i; s; }), x);
    printf("argument %d\n", n);
    n = add3(f(1), ({ int s = 0; while (s < 5) s += 2; s; }), f(2));
    printf("arguments %d\n", n);
    n = x + ({ int s = 0; while (s < 7) s += 3; s; });
    printf("operand %d\n", n);
    n = x > 3 ? ({ int s = 0; for (int j = 0; j < 4; j++) s += j; s; }) : -1;
    printf("?: %d\n", n);
    n = x && ({ int s = 0; while (s < 2) s++; s; }) == 2;
    printf("&& %d\n", n);
    a[f(2)] = ({ int s = 0; for (int j = 0; j < 5; j++) s += j; s; });
    printf("lvalue %d\n", a[2]);
    ll = ll + ({ long long s = 0; while (s < 3) s++; s; });
    printf("long long %lld\n", ll);
    d = d * ({ double s = 0; for (int j = 0; j < 3; j++) s += 0.5; s; });
    printf("double %g\n", d);
}

static void cleanups(void)
{
    int n = 0;

    for (__attribute__((cleanup(cl))) int k = 0; k < 4; k++) {
        __attribute__((cleanup(cl))) int b = k * 10;
        if (k == 1)
            continue;
        if (k == 2)
            break;
        n += b;
    }
    printf("cleanups %d\n", n);
}

int main(void)
{
    strings();
    shadows();
    jumps();
    operands();
    cleanups();
    return 0;
}
