/* The address of an array of a length known at run time is the array's, not
   that of the place the compiler keeps the array's address in. */
int printf(const char *, ...);

static int far_one(int n, int (*q)[n][3])
{
    return (*q)[n - 1][2] + (int)(sizeof *q);
}

static int near_one(int n)
{
    int a[n];
    int (*p)[n] = &a;

    for (int i = 0; i < n; i++)
        a[i] = i * i;
    (*p)[0] = 100;
    return a[0] + (*p)[n - 1] + ((void *)&a == (void *)a)
           + ((char *)(&a + 1) - (char *)&a);
}

static int aligned(int n)
{
    _Alignas(64) char c[n];
    char (*p)[n] = &c;

    c[n - 1] = 5;
    return (*p)[n - 1] + (int)((unsigned long)&c % 64);
}

int main(void)
{
    for (int n = 2; n < 6; n++) {
        int cube[n][3];

        cube[n - 1][2] = 7;
        printf("%d %d %d\n", far_one(n, &cube), near_one(n), aligned(n));
    }
    return 0;
}
