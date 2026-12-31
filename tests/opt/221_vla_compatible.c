/* Array types of which one's length is known only at run time are compatible, whatever the other's is
   (C23 6.7.7.3 p6): a function's prototypes with [*], [n] and [4], and pointers to such arrays. */
#include <stdio.h>
static int sum(int n, int [*], int (*)[*][3]);
static int sum(int n, int p[n], int (*q)[n][3]) { return p[n - 1] + (*q)[n - 1][2] + (int)sizeof(*q); }
static int fixed(int n, int (*p)[n]);
static int fixed(int n, int (*p)[4]) { return (*p)[n]; }
int main(void)
{
    int four[4] = { 1, 2, 3, 4 }, n = 4, cube[2][4][3] = { 0 };
    int (*p)[n] = &four, (*q)[4] = p;
    cube[0][3][2] = 50;
    printf("%d %d\n", sum(4, four, cube), fixed(2, p));
    printf("%d %d\n", _Generic(q, int (*)[4]: 1, default: 2), _Generic(p, int (*)[4]: 1, default: 2));
    printf("%d %d\n", _Generic(q, int (*)[5]: 1, default: 2), _Generic(p, long (*)[4]: 1, int *: 3, default: 2));
    return 0;
}
