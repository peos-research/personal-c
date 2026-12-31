/* The addresses of a block's own labels (__label__) where the block ends after a return or a goto:
   pecc left their symbols undefined, and the program did not link. */
#include <stdio.h>
__attribute__((noinline)) static int walk(int a, int b)
{
    __label__ zero, one;
    static const void *const to[] = { &&zero, &&one };
    int n = 0;
    goto *to[a & 1];
zero: a += 3; if (n++ > 3) goto out; goto *to[a & 1];
one: a += b; if (n++ > 5) goto out; goto *to[a & 1];
out:
    return a;
}
__attribute__((noinline)) static int inner(int a)
{
    {
        __label__ up, down, end;
        const void *p = a & 1 ? &&up : &&down;
        goto *p;
    up: a += 10; goto end;
    down: a -= 10; goto end;
    end: goto after;
    }
after:
    for (;;) {
        __label__ here;
        const void *p = &&here;
        if (a > 50) return a;
        goto *p;
    here: a *= 2; continue;
    }
}
int main(void)
{
    printf("%d %d %d %d\n", walk(1, 2), walk(4, 7), inner(3), inner(40));
    return 0;
}
