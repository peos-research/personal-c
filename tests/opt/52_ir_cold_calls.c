/* A call in a function's cold part (OPTI_NORETURN: an assertion's failing
   arm, written to a section of its own and put after the function's code)
   keeps the IR's note of it (its argument registers, its result, whether
   it returns) with it: the note had the cold section's offset and named
   the call that ends at that offset of the text section, which then never
   returned (its block ended there and what came after ran on undefined
   registers: ngtcp2_strm_streamfrq_pop's fr, read through a slot never
   written) or took its result from the wrong registers. The functions
   come first in the text section and their checks before calls of every
   size, so ends meet. The expected output is gcc's (-O0). */
#include <stdio.h>
#include <stdlib.h>

struct item { long type, flags, offset, len; long *data; };

__attribute__((noreturn, noinline)) static void failed(const char *e, const char *file, int line, const char *func);
__attribute__((noinline)) static long f1(long a);
__attribute__((noinline)) static long f2(long a, long b);
__attribute__((noinline)) static long f3(long a, long b, long c);
__attribute__((noinline)) static double fd(double a, long b);
__attribute__((noinline)) static long take(struct item **out, struct item *all, long n);

#define CHECK(x) ((x) ? (void)0 : failed(#x, __FILE__, __LINE__, __func__))

/* (calls of three sizes close together, then checks: the cold calls'
   offsets start again from 0, so their ends meet some of the calls';
   t, made before each call and read after it, is gone when a call ends
   its block) */
#define C4(a) CHECK(s != (a)); CHECK(s != (a) + 1); CHECK(s != (a) + 2); CHECK(s != (a) + 3)
#define S3 t = (s & 0xffffff) * 5 + 7; s = f1(s & 0xffffff) + t; s = f2(s, t); s = f3(s, 1, t & 7)
#define S12 S3; S3; S3; S3
__attribute__((noinline)) static long chain(long s)
{
    long t, s0 = s;
    S12; S12; S12; S12; S12; S12; S12; S12;
    C4(1000001); C4(1000011); C4(1000021); C4(1000031); C4(1000041); C4(1000051);
    C4(1000061); C4(1000071); C4(1000081); C4(1000091); C4(1000101); C4(1000111);
    S3;
    return s + s0;
}

/* (ngtcp2_strm_streamfrq_pop's shape: a pointer into what a call gave
   back, checks, then calls whose results and the pointer are read) */
__attribute__((noinline)) static long pop(struct item *all, long n, long left, long *res)
{
    struct item *it = NULL, *fr;
    long s = 0, len;
    CHECK(n < 1000);
    CHECK(left >= 0);
    CHECK(n != 1001);
    CHECK(n != 1002);
    CHECK(left != 1003);
    CHECK(left != 1004);
    CHECK(n != 1005);
    CHECK(left != 1006);
    if (take(&it, all, n) != 0)
        return -1;
    fr = it;
    len = f1(fr->len);
    if (fr->type == 8 && left < len && left < 256)
        return 1;
    CHECK(fr->offset >= 0);
    s += f2(len, fr->offset);
    CHECK(s != 12345);
    s += f3(s, fr->flags, fr->len);
    CHECK(fr->data != NULL);
    CHECK(fr->data[0] < 1000000);
    s += f1(fr->data[0]);
    CHECK(s > -1000000);
    s += f2(s, f1(left));
    CHECK(fr->len <= 64);
    s += f3(f1(s), f2(fr->type, left), fr->offset);
    CHECK(left != 77);
    s += (long)fd((double)s, fr->len);
    CHECK(s != 99);
    s += f1(f2(f3(s, 1, 2), 3));
    CHECK(fr->flags >= 0 && fr->flags < 100);
    s += f2(fr->flags, f1(fr->type));
    CHECK(n != 999);
    s += f3(s, s, s);
    CHECK(left != 12345);
    s += f1(fr->offset);
    s -= f2(fr->len, s);
    s += f1(f1(fr->flags));
    s ^= f3(fr->type, fr->len, s);
    s += (long)fd((double)fr->offset, s & 15);
    s += f2(f1(s & 1023), fr->len);
    *res = s;
    return fr->type + fr->len;
}

/* the same with more checks and more calls between them, in a loop */
__attribute__((noinline)) static long many(const long *a, long n)
{
    long s = 0, i;
    for (i = 0; i < n; i++) {
        CHECK(a[i] >= -100);
        CHECK(a[i] != 101);
        CHECK(a[i] != 102);
        CHECK(a[i] != 103);
        CHECK(a[i] != 104);
        s += f1(a[i]);
        CHECK(a[i] <= 100);
        s = f2(s, a[i]);
        CHECK(i < 64);
        CHECK(s != 424242);
        s ^= f3(s, i, a[i]);
        CHECK(s != 7777777);
        CHECK(s != 7777778);
        CHECK(s != 7777779);
        s += f1(f1(s & 255));
        CHECK(s != 1);
        s -= (long)fd((double)(s & 1023), i);
        s += f2(f1(s & 63), i);
        s ^= f3(f1(i), f2(s & 7, i), a[i]);
        s += f1(s & 4095);
    }
    return s;
}

static void failed(const char *e, const char *file, int line, const char *func)
{
    printf("failed %s %d %s %d\n", e, line, func, file != NULL);
    exit(3);
}

static long f1(long a) { return a * 3 + 1; }
static long f2(long a, long b) { return a - 2 * b; }
static long f3(long a, long b, long c) { return (a ^ b) + c; }
static double fd(double a, long b) { return a * 0.5 + (double)b; }

static long take(struct item **out, struct item *all, long n)
{
    *out = n > 0 ? &all[n - 1] : NULL;
    return n > 0 ? 0 : -1;
}

int main(void)
{
    long d0[] = { 5, 6 }, d1[] = { 70 };
    struct item all[3] = { { 8, 2, 10, 3, d0 }, { 1, 4, 20, 9, d1 }, { 6, 7, 30, 12, d0 } };
    long res = 0, a[40], i, r;
    for (i = 3; i >= 0; i--) {
        res = 0;
        r = pop(all, i, 100, &res);
        printf("%ld %ld\n", r, res);
    }
    res = 0;
    printf("%ld %ld\n", pop(all, 1, 2, &res), res);
    for (i = 0; i < 40; i++)
        a[i] = (i * 37) % 201 - 100;
    printf("%ld\n", many(a, 40));
    printf("%ld\n", many(a + 5, 13));
    for (i = -2; i < 3; i++)
        printf("%ld\n", chain(i * 1000));
    pop(all, 2, 77, &res);
    return 0;
}
