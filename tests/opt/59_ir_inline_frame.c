/* IR.18: functions that keep a frame of their own are inlined, their
   objects moved below the caller's: an out parameter (get(c, p, &v)), a
   small struct built with memset and returned, an array indexed, a local
   whose address another function keeps for a while, the same function
   copied in twice in one caller (two places, not one), and in a loop. The
   bodies have a statement before their return, so the front's inliner
   leaves them to the IR's. The expected output is gcc's. */
#include <stdio.h>
#include <string.h>

struct len {
    float px;
    float pct;
    unsigned kind;
};

struct sv {
    int kind;
    int kw;
};

static struct sv table[8] = { { 1, 10 }, { 2, 20 }, { 1, 30 }, { 0, 0 }, { 1, 50 }, { 2, 60 }, { 1, 70 }, { 1, 80 } };

__attribute__((noinline)) static int get(int p, const struct sv **out)
{
    if (p < 0 || p >= 8 || !table[p].kind)
        return 0;
    *out = &table[p];
    return 1;
}

/* an out parameter: v's address goes to get */
static unsigned char kw8(int p, unsigned char parent)
{
    const struct sv *v;
    if (!get(p, &v))
        return parent;
    return v->kind == 1 ? (unsigned char)v->kw : 0;
}

/* a struct made in the frame and returned */
static struct len mklen(float px, float pct, int kind)
{
    struct len r;
    memset(&r, 0, sizeof r);
    r.px = px;
    r.pct = pct;
    r.kind = (unsigned)kind;
    return r;
}

/* an array of its own, indexed */
static int digits(unsigned x)
{
    char b[12];
    int n = 0;
    do
        b[n++] = (char)('0' + x % 10);
    while ((x /= 10) && n < 12);
    int s = 0;
    for (int i = 0; i < n; i++)
        s = s * 3 + b[i];
    return s;
}

static int *kept;
__attribute__((noinline)) static void keep(int *p)
{
    kept = p;
}
__attribute__((noinline)) static int peek(void)
{
    return *kept;
}

/* a local whose address another function keeps until the end */
static int held(int x)
{
    int h = x * 7;
    keep(&h);
    h += 1;
    return peek() + x;
}

__attribute__((noinline)) static float lens(int n)
{
    float s = 0;
    for (int i = 0; i < n; i++) {
        struct len a = mklen((float)i, 50.0f, i & 3);
        struct len b = mklen(2.0f, (float)i, 1);
        s += a.px * a.kind + b.pct + (float)b.kind;
    }
    return s;
}

__attribute__((noinline)) static int run(int n)
{
    int s = 0;
    for (int i = 0; i < n; i++)
        s += kw8(i % 10, 99) + kw8(7 - i % 8, 5);
    return s + digits((unsigned)n * 12345u) + digits(7u) + held(n) + held(n + 1);
}

int main(void)
{
    printf("%d %.1f\n", run(40), lens(25));
    printf("%d %d %d\n", kw8(3, 42), kw8(1, 42), kw8(-1, 9));
    return 0;
}
