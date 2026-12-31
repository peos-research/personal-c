/* Vectors in thread-local variables. With AVX pecc made their address with
 * lea, which knows no segment: each load and store faulted. */
#include <stdio.h>

typedef int v4 __attribute__((vector_size(16)));
typedef int v8 __attribute__((vector_size(32)));
typedef int v16 __attribute__((vector_size(64)));
typedef float f8 __attribute__((vector_size(32)));

static _Thread_local v4 t4 = { 11, 12, 13, 14 };
_Thread_local v8 t8 = { 1, 2, 3, 4, 5, 6, 7, 8 };
_Thread_local v16 t16 = { 21, 22, 23, 24, 25, 26, 27, 28 };
static _Thread_local f8 tf = { 0.5f, 1.5f, 2.5f };
static _Thread_local v8 a8[3];
static _Thread_local struct { int before; v8 v; } in = { 9, { 100, 200 } };

#define N __attribute__((noinline))
N static int of4(int i) { v4 x = t4; x += i; t4 = x; return x[1] + x[3]; }
N static int of8(int i) { v8 x = t8; x += i; t8 = x; return x[1] + x[7]; }
N static int of16(int i) { v16 x = t16; x += i; t16 = x; return x[1] + x[7]; }
N static float off(float i) { f8 x = tf; x += i; tf = x; return x[1] + x[7]; }
N static int in_array(int i) { a8[i] = t8 + 1; a8[2] += a8[i]; return a8[i][2] + a8[2][3]; }
N static int in_struct(int i) { in.v += i; return in.v[0] + in.v[1] + in.before; }

int main(void)
{
    printf("%d\n", of4(1));
    printf("%d\n", of4(2));
    printf("%d\n", of8(1));
    printf("%d\n", of8(2));
    printf("%d\n", of16(1));
    printf("%d\n", of16(2));
    printf("%.1f\n", off(1));
    printf("%d\n", in_array(1));
    printf("%d\n", in_struct(3));
    printf("%d %d %d %d\n", t4[0], t8[0], t16[0], in.v[7]);
    return 0;
}
