/* memcmp and bcmp of a constant size inline (IR.23, -fopt-irstr): each
   size from 0 to 34, its result tested against zero (the pieces xored and
   ored) and its sign read (each piece byte-swapped and compared
   unsigned), against a byte loop, for a difference at each place and of
   each kind (a byte with its high bit set: unsigned), and against string
   literals; strlen of a literal its length. The expected output is gcc's. */
#include <stdio.h>
#include <string.h>

int bcmp(const void *, const void *, size_t);

static unsigned char A[64], B[64];

static int ref(const unsigned char *a, const unsigned char *b, int n)
{
    int i;
    for (i = 0; i < n; i++)
        if (a[i] != b[i])
            return a[i] < b[i] ? -1 : 1;
    return 0;
}

static int sgn(int x)
{
    return (x > 0) - (x < 0);
}

static int bad;

#define SIZE(N) \
    __attribute__((noinline)) static int eq##N(const void *a, const void *b) { return memcmp(a, b, N) == 0; } \
    __attribute__((noinline)) static int ne##N(const void *a, const void *b) { if (memcmp(a, b, N)) return 5; return 9; } \
    __attribute__((noinline)) static int not##N(const void *a, const void *b) { return !memcmp(a, b, N); } \
    __attribute__((noinline)) static int ord##N(const void *a, const void *b) { return memcmp(a, b, N); } \
    __attribute__((noinline)) static int lt##N(const void *a, const void *b) { return memcmp(a, b, N) < 0; } \
    __attribute__((noinline)) static int bc##N(const void *a, const void *b) { return bcmp(a, b, N) != 0; } \
    static void check##N(int at) \
    { \
        int r = ref((const unsigned char *)A + at, (const unsigned char *)B + at, N); \
        if (eq##N(A + at, B + at) != (r == 0) || ne##N(A + at, B + at) != (r ? 5 : 9) \
            || not##N(A + at, B + at) != (r == 0) || sgn(ord##N(A + at, B + at)) != r \
            || lt##N(A + at, B + at) != (r < 0) || bc##N(A + at, B + at) != (r != 0)) { \
            printf("size %d at %d: wrong (%d)\n", N, at, r); \
            bad++; \
        } \
    }
SIZE(0) SIZE(1) SIZE(2) SIZE(3) SIZE(4) SIZE(5) SIZE(6) SIZE(7) SIZE(8) SIZE(9)
SIZE(10) SIZE(11) SIZE(12) SIZE(13) SIZE(14) SIZE(15) SIZE(16) SIZE(17) SIZE(18) SIZE(19)
SIZE(20) SIZE(21) SIZE(22) SIZE(23) SIZE(24) SIZE(25) SIZE(26) SIZE(27) SIZE(28) SIZE(29)
SIZE(30) SIZE(31) SIZE(32) SIZE(33) SIZE(34)

static void check_all(int at)
{
    check0(at); check1(at); check2(at); check3(at); check4(at); check5(at); check6(at);
    check7(at); check8(at); check9(at); check10(at); check11(at); check12(at); check13(at);
    check14(at); check15(at); check16(at); check17(at); check18(at); check19(at); check20(at);
    check21(at); check22(at); check23(at); check24(at); check25(at); check26(at); check27(at);
    check28(at); check29(at); check30(at); check31(at); check32(at); check33(at); check34(at);
}

/* a literal: the keywords a module's prefetch looks for */
__attribute__((noinline)) static int is_import(const char *p) { return memcmp(p, "import", 6) == 0; }
__attribute__((noinline)) static int kw(const char *p)
{
    if (!memcmp(p, "export", 6))
        return 1;
    if (memcmp(p, "function", 8) == 0)
        return 2;
    return memcmp(p, "async!", 6) < 0 ? 3 : 4;
}
__attribute__((noinline)) static unsigned long lens(void)
{
    static const char k[] = "constant";
    return strlen("") * 1000000 + strlen("hello") * 10000 + strlen(k) * 100 + strlen("a\0b");
}

int main(void)
{
    int i, at, d;
    long n = 0;
    for (at = 0; at < 3; at++) {
        /* equal; then a difference at each place, each way, high bits too */
        for (i = 0; i < 64; i++)
            A[i] = B[i] = (unsigned char)(i * 37 + 11);
        check_all(at);
        n++;
        for (d = 0; d < 36; d++) {
            static const unsigned char kinds[][2] = { { 1, 2 }, { 2, 1 }, { 0x7f, 0x80 }, { 0x80, 0x7f }, { 0, 0xff }, { 0xfe, 0x01 } };
            int k;
            for (k = 0; k < 6; k++) {
                for (i = 0; i < 64; i++)
                    A[i] = B[i] = (unsigned char)(i * 37 + 11);
                A[at + d] = kinds[k][0], B[at + d] = kinds[k][1];
                /* (a later difference the other way: the first decides) */
                if (at + d + 3 < 64)
                    A[at + d + 3] = 0, B[at + d + 3] = 0xff;
                check_all(at);
                n++;
            }
        }
    }
    printf("%ld rounds, %d wrong\n", n, bad);
    printf("%d %d %d %d %d\n", is_import("import x"), is_import("impart x"), kw("export {"), kw("function f"), kw("async f"));
    printf("%d %d\n", kw("zzzzzzzz"), kw("aaaaaaaa"));
    printf("%lu\n", lens());
    return 0;
}
