/* OPTI_IR: volatile accesses through pointers the code keeps in its frame
   (at -O0 a local; the load of the pointer is made inside the volatile
   access's code, so it is marked too): such a frame slot stays memory for
   every access, its stores too (pecc-fuzz csmith 343). And volatile locals
   read in a loop, written between. The expected output is gcc's (-O0). */
#include <stdio.h>

static volatile unsigned char vb[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
static volatile int vg = 5;

static volatile unsigned char *vp(void) { return vb; }
static volatile int *gp(void) { return &vg; }

static unsigned through(int n)
{
    volatile unsigned char *p = vp();
    volatile int *q = gp();
    unsigned s = 0;
    int i;
    for (i = 0; i < n; i++) {
        s = s * 3 + p[i & 7] * (i + 1);
        *q += i;
        p = i & 1 ? vp() + 1 : vp();
        s ^= (unsigned)*q;
    }
    return s;
}

static int locals(int n)
{
    volatile int a = 1;
    int b = 2, i;
    for (i = 0; i < n; i++) {
        a = a + b;
        b = a - i;
    }
    return a * 7 + b;
}

int main(void)
{
    unsigned t1 = through(5), t2 = through(17); /* (in this order: vg) */
    printf("through %u %u\n", t1, t2);
    printf("locals %d %d\n", locals(3), locals(11));
    return 0;
}
