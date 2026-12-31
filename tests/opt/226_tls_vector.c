/* A thread-local vector, loaded and stored whole: its address is the thread's,
   not the offset alone (vg_mem's lea had no use for the %fs before it). */
#include <stdio.h>

typedef int v4 __attribute__((vector_size(16)));
typedef double v4d __attribute__((vector_size(32)));
typedef short v32 __attribute__((vector_size(64)));
static __thread v4 a = { 1, 2, 3, 4 };
__thread v4d b[2] = { { 0.5, 1.5, 2.5, 3.5 }, { 1 } };
static __thread v32 c = { [31] = 7 };

static __attribute__((noinline)) v4 *at(void) { return &a; }
static __attribute__((noinline)) void step(int n)
{
    a += (v4){ n, n, n, n };
    b[1] = b[0] * 2 + b[1];
    b[n & 1] += 1;
    c = c + c;
}

int main(void)
{
    step(1), step(2);
    v4 d = *at();
    printf("%d %d %d %d, %g %g, %g, %d\n", d[0], d[1], a[2], a[3], b[0][3], b[1][0], b[1][3], c[31]);
    return 0;
}
