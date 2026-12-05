/* The address one past a local object (&a + 1, the end of a) can equal
   the own address of the object after it in the frame (&b). The IR
   merged the two (GVN: the same lea), keeping the mark that it is b's own
   address, and once a call was inlined the frame was looked at again
   (ir_promote after the passes): a's end no longer escaped, a became a
   value, and what the callee wrote through end[-1] was lost. QuickJS's
   OP_inc_loc passes &op1 + 1 so: a string counter's l++ in a loop stayed
   the string, and the value was freed twice (Speedometer's Backbone
   TodoMVC hung, the webview crashed). The expected output is gcc's. */
#include <stdarg.h>
#include <stdio.h>

struct V {
    long a;
    long b;
};

__attribute__((noinline)) static int bump(struct V *end)
{
    end[-1].a += 1;      /* (QuickJS's sp[-1]: the value before end) */
    end[-1].b = 7;
    return 0;
}

__attribute__((noinline)) static void clear(struct V *p)
{
    p->a = 100;
    p->b = 200;
}

__attribute__((noinline)) static int vsum(int n, ...)
{
    va_list ap;
    int s = 0;
    va_start(ap, n);
    while (n-- > 0)
        s += va_arg(ap, int);
    va_end(ap);
    return s;
}

/* a call the IR inlines (the front's inliner leaves a body with a
   statement before its return): the frame is looked at again after it */
static int tiny(int x)
{
    int y = x + 1;
    if (y > 1000)
        y = vsum(1, y);
    return y;
}

__attribute__((noinline)) static long run(struct V *buf, int n)
{
    struct V b;
    clear(&b);           /* (b's own address) */
    for (int i = 0; i < n; i++) {
        struct V a = buf[i];
        if (bump(&a + 1))
            return -1;
        buf[i] = a;
    }
    return tiny(n) + b.a + b.b;
}

__attribute__((noinline)) static long run2(struct V *buf, int n)
{
    struct V a, b;
    long s = 0;
    clear(&b);
    a = buf[0];
    for (int i = 0; i < n; i++) {
        if (bump(&a + 1))
            return -1;
        s += a.a;
    }
    buf[0] = a;
    return tiny((int)s) + b.a;
}

int main(void)
{
    struct V buf[4] = { { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 } };
    long r = run(buf, 4);
    printf("%ld: %ld %ld %ld %ld / %ld %ld\n", r, buf[0].a, buf[1].a, buf[2].a, buf[3].a, buf[0].b, buf[3].b);
    r = run2(buf, 3);
    printf("%ld: %ld %ld\n", r, buf[0].a, buf[0].b);
    return 0;
}
