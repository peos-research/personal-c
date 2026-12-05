/* C23 empty initializers = {}: scalars, aggregates, VLAs, compound literals */
#include <stdio.h>
#include <string.h>
struct S { int a; double d; char s[4]; };
static int gi = {};
static struct S gs = {};
static int ga[3] = {};
static double gd = {};
static int *gp = {};
int main(void) {
    int junk[64];
    memset(junk, 0x55, sizeof junk);
    (void)junk;
    int li = {};
    struct S ls = {};
    int la[5] = {};
    double ld = {};
    char *lp = {};
    int n = 4;
    int vla[n] = {};
    struct S cl = (struct S){};
    printf("%d %d %g %d %g %p\n", gi, gs.a + gs.s[3], gs.d, ga[2], gd, (void *)gp);
    printf("%d %d %g %d %g %p %d %d\n", li, ls.a + ls.s[3], ls.d, la[4], ld, (void *)lp, vla[3], cl.a);
    int sum = 0;
    for (int i = 0; i < 3; i++) {
        int v[n] = {};
        sum += v[i];
        v[i] = 7;
    }
    printf("%d\n", sum);
    return 0;
}
