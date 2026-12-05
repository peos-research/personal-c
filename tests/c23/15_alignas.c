/* alignas beyond the stack alignment (16) on locals and VLAs */
#include <stdio.h>
#include <stdint.h>
#include <string.h>
struct big { _Alignas(256) char c[3]; };
static int check(void *p, int a) { return ((uintptr_t)p & (a - 1)) == 0; }
static int rec(int n) {
    alignas(1024) int var = n;
    alignas(64) char buf[100] = "hello";
    struct big b = { "ab" };
    if (!check(&var, 1024) || !check(buf, 64) || !check(&b, 256)) return -1000;
    int r = n ? rec(n - 1) : 0;
    var += 1;
    return r + var + (int)strlen(buf) + b.c[1];
}
int main(void) {
    alignas(32) double d = 1.5;
    _Alignas(128) long l;
    l = 7;
    d *= 2;
    printf("%d %d %d %g %ld\n", check(&d, 32), check(&l, 128), rec(3), d, l);
    return 0;
}
