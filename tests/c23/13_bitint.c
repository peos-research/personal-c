/* C23 _BitInt(N), N <= 64 */
#include <stdio.h>
#include <limits.h>

typedef _BitInt(7) s7;
typedef unsigned _BitInt(7) u7;
typedef _BitInt(13) s13;
typedef unsigned _BitInt(33) u33;
typedef _BitInt(64) s64;

static s7 add7(s7 a, s7 b) { return a + b; }
static u7 mul7(u7 a, u7 b) { return a * b; }
struct S { s7 a; u33 b; s13 c; };

int main(void) {
    s7 a = 63, b = 1;
    u7 ua = 127, ub = 1;
    printf("%d %d\n", (int)(s7)(a + b), (int)(u7)(ua + ub));
    printf("%d %d %d\n", (int)add7(60, 3), (int)mul7(100, 3), (int)(u7)300);
    printf("%zu %zu %zu %zu %zu\n", sizeof(s7), sizeof(s13), sizeof(u33), sizeof(s64), sizeof(struct S));
    printf("%d %d %d\n", _Generic(a + b, s7: 1, int: 2, default: 0),
           _Generic(a + 1, s7: 1, int: 2, default: 0),
           _Generic(ua + 1u, u7: 1, unsigned: 2, default: 0));
    printf("%d %d %d\n", _Generic((u33)1 + 1, u33: 1, default: 0),
           _Generic(1wb, _BitInt(2): 1, default: 0), _Generic(255uwb, unsigned _BitInt(8): 1, default: 0));
    printf("%d %d\n", _Generic(-1wb, _BitInt(2): 1, default: 0), _Generic(~a, s7: 1, default: 0));
    u33 big = 0x1FFFFFFFFuwb;
    big += 1;
    printf("%llu\n", (unsigned long long)big);
    s13 c = -4096;
    c -= 1;
    printf("%d\n", (int)c);
    s64 d = 0x7fffffffffffffffwb;
    printf("%lld %d\n", (long long)d, (int)(d > 0));
    struct S s = { -3, 5, 4095 };
    s.c++;
    printf("%d %llu %d\n", (int)s.a, (unsigned long long)s.b, (int)s.c);
    s7 sh = 1;
    sh <<= 6;
    printf("%d %d\n", (int)sh, (int)(sh >> 2));
    u7 m = 5;
    m = -m;
    printf("%d %d\n", (int)m, (int)(m / 3));
    _BitInt(5) arr[3] = { 15, -16, 7 };
    int sum = 0;
    for (int i = 0; i < 3; i++) sum += arr[i];
    printf("%d %d\n", sum, (int)(arr[0] + arr[2] > arr[1]));
    printf("%d\n", __BITINT_MAXWIDTH__ >= 64);
    double f = 3.75;
    s7 fi = f;
    printf("%d %g\n", (int)fi, (double)(s7)-5);
    return 0;
}
