/* A function of more blocks than the IR takes: it stays as it was made. */
#include <stdio.h>
typedef unsigned u32;
#define A(k) if (x & (k)) s += x ^ (k); x = x * 5 + 1;
#define B(k) A(k) A(k + 1) A(k + 2) A(k + 3) A(k + 4) A(k + 5) A(k + 6) A(k + 7)
#define C(k) B(k) B(k + 8) B(k + 16) B(k + 24) B(k + 32) B(k + 40) B(k + 48) B(k + 56)
#define D(k) C(k) C(k + 64) C(k + 128) C(k + 192) C(k + 256) C(k + 320) C(k + 384) C(k + 448)
__attribute__((noinline)) static u32 many(u32 x)
{
    u32 s = 0;
    D(1) D(513) D(1025) D(1537) C(77)
    return s ^ x;
}
int main(void)
{
    for (u32 i = 0; i < 5; i++)
        printf("%x\n", many(i * 0x12345));
    return 0;
}
