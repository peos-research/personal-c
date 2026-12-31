/* Forms of C that no other test here uses: long double after long, attributes in odd places, packed whole-width
   bit-fields, a returned bit-field of a statement expression with a cleanup,
   parent frames, structs in a register of asm, structs of a general and an
   xmm register before "...", K&R functions, VLA parameters, long double
   conversions and comparisons, vector and aggregate initializers. */
#include <stdio.h>
#include <stdint.h>
#include <stdarg.h>
#include <string.h>

static int bad;
#define CHECK(x) do { if (!(x)) bad++, printf("line %d: %s\n", __LINE__, #x); } while (0)

/* types */
double long dl1 = 1.5;
long double dl2 = 2.5;
typedef int in_mode __attribute__((mode(DI)));
int __attribute__((mode(QI))) byte_mode;
int *__attribute__((aligned(16))) odd_pointer;
int *_Atomic atomic_pointer;
struct packed_whole { unsigned char c; unsigned a : 32; unsigned short b : 16; } __attribute__((packed));
struct one { signed char v; };
struct two { short v; };
struct four { int v; };
struct eight { long long v; };

static void types(void)
{
    struct packed_whole p = { 1, 0x89abcdefu, 0x1234 };
    CHECK(sizeof dl1 == 16 && dl1 + dl2 == 4.0L);
    CHECK(sizeof(in_mode) == 8 && sizeof byte_mode == 1);
    CHECK(odd_pointer == NULL && atomic_pointer == NULL);
    CHECK(sizeof p == 7 && p.a == 0x89abcdefu && p.b == 0x1234);
    p.a++, p.b -= 0x35;
    CHECK(p.c == 1 && p.a == 0x89abcdf0u && p.b == 0x11ff);
}

/* structs in a register: asm operands */
static void asm_structs(void)
{
    struct one a = { -5 }, ao;
    struct two b = { -500 }, bo;
    struct four c = { -50000 }, co;
    struct eight d = { -5000000000ll }, d2;
    int x, y, z;
    __asm__("movsbl %b1, %0" : "=r"(x) : "q"(a));
    __asm__("movswl %w1, %0" : "=r"(y) : "r"(b));
    __asm__("movl %1, %0" : "=r"(z) : "r"(c));
    __asm__("movq %1, %0" : "=r"(d2.v) : "r"(d));
    CHECK(x == -5 && y == -500 && z == -50000 && d2.v == d.v);
    (void)ao, (void)bo, (void)co;
}

/* a cleanup, and values read before it runs */
static int cleaned;
static void clean(int *p) { cleaned += *p, *p = -1; }
struct bits { int a : 5; unsigned b : 11; };

static int cleanup_bits(struct bits *s)
{
    int r = ({ int k __attribute__((cleanup(clean))) = 3; s->b = 77; s->b; });
    r += ({ int k __attribute__((cleanup(clean))) = 4; s->a = -3; s->a; });
    return r;
}
static int cleanup_return(struct bits *s)
{
    int k __attribute__((cleanup(clean))) = 5;
    s->b += k;
    return s->b;
}

/* frames */
static __attribute__((noinline)) void *own_frame(void) { return __builtin_frame_address(0); }
static __attribute__((noinline)) int frames(void)
{
    void **f = __builtin_frame_address(0), *up = __builtin_frame_address(1);
    void *r = __builtin_return_address(0), *r1 = __builtin_return_address(1);
    return f[0] == up && f[1] == r && r1 == ((void **)up)[1] && own_frame() != (void *)f;
}
static __attribute__((noinline)) int frames_outer(void) { return frames() + 1; }

/* one general and one xmm register, before "..." */
struct mixed { long i; double d; };
struct mixed2 { double d; long i; };
static __attribute__((noinline)) double after_mixed(struct mixed a, struct mixed2 b, int n, ...)
{
    va_list ap;
    double s = (double)a.i * a.d + b.d * (double)b.i;
    va_start(ap, n);
    while (n-- > 0) {
        s += va_arg(ap, int);
        s += va_arg(ap, double);
        struct mixed m = va_arg(ap, struct mixed);
        s += (double)m.i - m.d;
    }
    va_end(ap);
    return s;
}
/* an empty struct among the arguments */
struct empty { };
static __attribute__((noinline)) int with_empty(int a, struct empty e, int b) { (void)e; return a * 10 + b; }

/* K&R */
static int old_sum(a, b, c) int a; char b; double c; { return a + b + (int)c; }
static old_default() { return; }

/* VLA parameters */
static int vla_sum(int n, int m, int a[n][m], int b[static 2])
{
    int s = b[0] + b[1];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < m; j++)
            s = s * 3 + a[i][j];
    return s + (int)(sizeof a[0] / sizeof(int));
}
static int vla_pointer(int n, int (*a)[n + 1], int k) { return a[1][k] + (int)sizeof *a; }
static int vla_pointers(int n, int (**a)[n], int (*b[])[n - 1][n])
{
    return (*a)[1][0] * 100 + (int)sizeof **a + (*b[0])[1][2] * 1000 + (int)sizeof *b[0];
}

/* a function returning a function's pointer, and one of a vector */
static int plus(int x) { return x + 1; }
static int (*pick(int k))(int) { return k ? plus : NULL; }
typedef int v4 __attribute__((vector_size(16)));
static __attribute__((noinline)) v4 v_add(v4 a, v4 b) { return a + b; }

/* aligned functions, constructors in their order */
static char order[8];
static int order_count;
__attribute__((constructor(300))) static void third(void) { order[order_count++] = 'c'; }
__attribute__((constructor(101))) static void first(void) { order[order_count++] = 'a'; }
__attribute__((constructor(200))) static void second(void) { order[order_count++] = 'b'; }
__attribute__((constructor)) static void last(void) { order[order_count++] = 'd'; }
__attribute__((aligned(256), noinline)) static int lined(int x) { return x ^ 1; }

static volatile long double vl = 304.9999999999999999L;
static volatile double vd = 7.5;
static volatile float vf = -2.25f;

static void floating(void)
{
    long double a = vl, b = vd, c = vf;
    CHECK((int)a == 304 && (long long)a == 304 && (unsigned)b == 7 && (short)c == -2);
    CHECK((unsigned long long)(b * 0x1p61L) == 0xf000000000000000ull);
    CHECK((_Bool)a && !(_Bool)(a - a));
    CHECK(a > b && b > c && c < b && a >= a && a <= a && a != b && !(a == b));
    CHECK(-c == 2.25L && a - b == 297.4999999999999999L);
    CHECK((double)(b / c) == 7.5 / -2.25 && (float)(c * 2) == -4.5f);
    CHECK((b ? 1 : 2) == 1 && (!c) == 0);
    a = __inf__;
    CHECK(__snan__ != __snan__);
    CHECK(__builtin_isinf(a) && !__builtin_isnan(a) && !__builtin_isfinite(a));
    b = a - a;
    CHECK(__builtin_isnan(b) && b != b && !(b < b) && !(b >= b));
}

static void constants(void)
{
    static const int land = (3 && 0) + 2 * (0 || 7) + 4 * (5ll && 6ll);
    static const char *strings[] = { ("abc" "def") + 1, "x" "y" };
    static const int spread[] = { 1, 2, [6] = 9, 10, [3 ... 4] = 5 };
    static const struct { int a, b[3]; char s[4]; } nest = { .b = { [1] = 4 }, .s = "abcd", .a = 8 };
    v4 v = { 1, 2 }, w = { [2] = 5, 6 };
    int i = 3;
    v4 x = { i, i + 1, 0, i * i };
    CHECK(land == 6);
    CHECK(!strcmp(strings[0], "bcdef") && !strcmp(strings[1], "xy"));
    CHECK(sizeof spread == 32 && spread[4] == 5 && spread[5] == 0 && spread[7] == 10);
    CHECK(nest.a == 8 && nest.b[0] == 0 && nest.b[1] == 4 && !memcmp(nest.s, "abcd", 4));
    v = v_add(v, v_add(w, x));
    CHECK(v[0] == 4 && v[1] == 6 && v[2] == 5 && v[3] == 15);
    CHECK(__builtin_constant_p(3 + 4) == 1 && __builtin_constant_p(i++) == 0 && i == 3);
}

static int never(int k)
{
    switch (k) {
    case 0: return 5;
    case 1: return 6;
    }
    __builtin_unreachable();
}

static int statement_attributes(int k)
{
    if (k > 3) __attribute__((unused)) k++;
    else k--;
    switch (k) {
    case 2: k += 10; __attribute__((fallthrough));
    case 5: k += 100;
    default: k += 1000;
    }
    return k;
}

int main(void)
{
    struct bits s = { 1, 2 };
    int grid[2][3] = { { 1, 2, 3 }, { 4, 5, 6 } }, two[2] = { 7, 8 };
    struct mixed m = { 3, 0.5 };
    struct mixed2 m2 = { 0.25, 4 };
    struct empty e;
    types();
    asm_structs();
    CHECK(cleanup_bits(&s) == 74 && cleaned == 7);
    CHECK(cleanup_return(&s) == 82 && cleaned == 12);
    CHECK(frames_outer() == 2);
    CHECK(after_mixed(m, m2, 2, 10, 0.5, m, 20, 0.25, m) == 1.5 + 1 + 10.5 + 2.5 + 20.25 + 2.5);
    CHECK(with_empty(4, e, 2) == 42);
    CHECK(old_sum(1, 2, 3.5) == 6);
    old_default();
    CHECK(vla_sum(2, 3, grid, two) == 11481);
    CHECK(vla_pointer(2, grid, 2) == 18);
    CHECK(vla_pointers(3, &(int (*)[3]){ grid }, (int (*[])[2][3]){ &grid }) == 6436);
    CHECK(pick(1)(4) == 5 && !pick(0));
    CHECK(!strcmp(order, "abcd"));
    CHECK(lined(6) == 7 && ((uintptr_t)lined & 255) == 0);
    floating();
    constants();
    CHECK(never(1) == 6);
    CHECK(statement_attributes(3) == 1112 && statement_attributes(4) == 1105);
    printf(bad ? "%d wrong\n" : "all right\n", bad);
    return 0;
}
