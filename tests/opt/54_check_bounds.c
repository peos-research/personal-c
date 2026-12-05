/* -fcheck-bounds (PECC-RELIABILITY.md CR7): every index into
   an array of known size is checked, i evaluated once; a constant index,
   sizeof and typeof, static initializers, flexible and one-element arrays
   are left alone. Built without the switch it runs as any program (the
   expected output is gcc's, -O0); bounds.rc builds it with the switch and
   checks the indexes past the end stop it. */
#include <stdio.h>
#include <string.h>

struct flex { int n; int d[]; };
struct old { int n; int d[1]; };
struct with { int a[5]; char name[8]; int m[3][4]; };

static int g[10];
static int *gp = &g[2 + 1];             /* a constant expression: no check */
static int calls;

static int next(int i) { calls++; return i; }

static int sum(const int *a, int n)
{
    int s = 0, i;
    for (i = 0; i < n; i++)
        s += a[i];                      /* a pointer: no check */
    return s;
}

int main(void)
{
    int loc[7], i, j, k = 0;
    struct with w;
    union { struct flex f; char room[64]; } u;
    struct old o;
    char str[] = "bounds";

    memset(&w, 0, sizeof w);
    for (i = 0; i < 10; i++)
        g[i] = i * 3;
    for (i = 0; i < 7; i++)
        loc[i] = g[i] + 1;
    for (i = 0; i < 3; i++)
        for (j = 0; j < 4; j++)
            w.m[i][j] = i * 4 + j;
    for (i = 0; i < 5; i++)
        w.a[i] = loc[i];
    /* i evaluated once: next() counted */
    calls = 0;
    k = loc[next(3)] + g[next(9)] + w.m[next(2)][next(3)];
    printf("%d %d\n", k, calls);
    printf("%d %d %zu\n", *gp, sum(g, 10), sizeof(loc[100]));   /* sizeof: no check */
    u.f.n = 2, u.f.d[0] = 5, u.f.d[1] = 6;                      /* flexible: no check */
    o.n = 1, o.d[0] = 9;
    printf("%d %d %d %c\n", u.f.d[1], o.d[0], w.m[2][3], str[5]);
    {
        /* a negative index is out of range too (as unsigned it is huge):
           only taken with the switch's test (BOUNDS_BAD) */
        int bad = 0;
#ifdef BOUNDS_BAD
        bad = BOUNDS_BAD;
#endif
        if (bad == 1)
            printf("%d\n", loc[next(7)]);       /* one past the end */
        if (bad == 2)
            printf("%d\n", g[next(-1)]);        /* before the start */
        if (bad == 3)
            printf("%d\n", w.m[1][next(4)]);    /* the inner array's end */
        if (bad == 4)
            str[next(7)] = 0;                   /* a store, past the terminator */
        if (bad == 5)
            printf("%d\n", (int)(&loc[next(8)] - loc));    /* past one past the end */
    }
    /* &a[n], one past the end, is an address C allows (a memmove of
       nothing to it: a service's set file) */
    printf("%d\n", (int)(&loc[next(7)] - loc));
    {
        /* a loop the front's vectorizer takes without the switch: with
           it, plain (a vector body stored one element of each eight) */
        static unsigned int fill[35];
        int bad = 0;
        for (i = 0; i < 35; i++)
            fill[i] = 0x406080;
        for (i = 0; i < 35; i++)
            bad += fill[i] != 0x406080;
        printf("%d\n", bad);
    }
    return 0;
}
