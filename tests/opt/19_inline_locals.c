/* OPTI_INLLOCALS: static functions { declarations; return e; } expanded
   where they are called (OPTI_INLINE's), each local of the body a local
   of the caller, declared and initialized in order. The cases: integer,
   unsigned, pointer, float and double locals, typedef'd and const ones,
   several declarators in one declaration, pointer declarators; a local
   whose initializer names an earlier one, a file-scope name a later local
   takes, a parameter; an expansion in another's initializer and in its
   e; two expansions on one line and in a loop; an argument with a side
   effect; a local whose address e takes; a call in an initializer;
   recursion (no expansion); and bodies the form refuses
   (a statement before return, an array, a static local), which stay
   calls. The expected output is gcc's (-O0). */
#include <stdio.h>
#include <stdint.h>

typedef unsigned long u64;
static int y = 100;             /* a later local's name, used before it */
static int counter;

static int next_id(void) { return ++counter; }

static inline u64 mix(u64 a, u64 b)
{
    u64 t = a * 0x9e3779b97f4a7c15ul, s = t ^ (b >> 7);
    const u64 r = (s << 13) | (s >> 51);
    return r + t;
}

static inline int ints(int a, unsigned b)
{
    int x = y + a, *p = &counter;
    unsigned y = b * 3u + (unsigned)x;
    return (int)(y % 1000u) + *p + x;
}

static inline double dbl(double v)
{
    double a = v * v, b = a - v;
    float f = (float)b;
    return a + b * f;
}

static inline double nested(double v)
{
    double d = dbl(v) + 1, e = dbl(d);
    return e - dbl(v * 2);
}

static inline int addr(int v)
{
    int k = v * 7;
    return *(&k) + (int)sizeof k;
}

static inline int calls(int v)
{
    int id = next_id(), w = v + id;
    return w * 10 + id;
}

/* refused: a statement before return */
static inline int stmt(int v)
{
    int t = v;
    t += 3;
    return t;
}

/* refused: an array */
static inline int arr(int v)
{
    int a[2] = { v, v + 1 };
    return a[0] + a[1];
}

/* refused: a static local */
static inline int stat(int v)
{
    static int n;
    return n += v;
}

static inline int rec(int v)
{
    int w = v - 1;
    return w <= 0 ? 0 : rec(w) + v;
}

int main(void)
{
    u64 h = 1;
    double s = 0;
    for (int i = 0; i < 10; i++) {
        h = mix(h, (u64)i) ^ mix((u64)i, h);
        s += nested((double)i / 4);
    }
    printf("%lx %a\n", h, s);
    printf("%d %d\n", ints(5, 7u), ints(-3, 4000000000u));
    printf("%a %a\n", dbl(1.5), nested(-0.75));
    int c1 = calls(1), c2 = calls(2), c3 = calls(next_id());
    printf("%d %d %d\n", addr(6), c1 + c2, c3);
    int s2 = stat(2), s3 = stat(3);
    printf("%d %d %d %d\n", stmt(4), arr(5), s2 + s3, rec(6));
    int a = 1, r = ints(a++, 9u);
    r += ints(a, 2u);
    a++;
    printf("%d %d\n", r, a);
    return 0;
}
