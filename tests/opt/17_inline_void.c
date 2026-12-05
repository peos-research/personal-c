/* OPTI_INLVOID (pecc, phase TO, peccgen.c's inl_record, inl_body):
   with -fopt-inline, a static void function whose body is expression
   statements, { e1; e2; ... }, or { return e; } with e void, is expanded
   where it is called: the statements in order, each as a statement (its
   value dropped, a volatile lvalue read). pecc's put16 (two checked
   stores through a parameter), stores through and to parameters,
   calls whose order shows, checks that leave (longjmp), a body that ends
   in a noreturn call, constant arguments, nested expansions, recursion,
   void calls in a comma, a conditional and a cast, the bodies that are
   not candidates: a declaration (a keyword or a typedef's name first), a
   label, an empty statement, an if, a return without a value, two calls
   (logv, outer: calls, by OPTI_INLVOID's own limit); and the
   frame of expansions in loops tested at the bottom (lit_*).
   The output is gcc's; code.sh checks which calls are expanded. */
#include <stdio.h>
#include <setjmp.h>
#include <stdint.h>
#include <string.h>

typedef __SIZE_TYPE__ pc_size;
typedef int T;
static jmp_buf env;
static const char pc_f0[] = "dns.pc";
#define PC_AT(line, col) ((unsigned)(line) << 12 | (unsigned)(col))

__attribute__((noreturn)) void pc_oob(const char *f, unsigned at, pc_size i, pc_size n)
{
    printf("  oob %s %u:%u: %lu of %lu\n", f, at >> 12, at & 4095,
           (unsigned long)i, (unsigned long)n);
    longjmp(env, 1);
}
__attribute__((noreturn)) void die(unsigned x) { printf("  die %u\n", x); longjmp(env, 2); }

static int seq;
int sink(int x) { printf("  sink %d (%d)\n", x, seq++); return x; }
int next(void) { return ++seq * 10; }

/* pecc's lowering of the resolver's put16 */
static void put16( uint8_t *pc_p_b, pc_size pc_n_b, uint32_t at, uint16_t v)
{
(*((pc_size)(at ) <  pc_n_b  ? (void)0 : pc_oob(pc_f0, 172038u /* 42:6 */, at ,  pc_n_b ), & pc_p_b [at ])) = (uint8_t)(v >> 8);
(*((pc_size)(at + 1 ) <  pc_n_b  ? (void)0 : pc_oob(pc_f0, 176134u /* 43:6 */, at + 1 ,  pc_n_b ), & pc_p_b [at + 1 ])) = (uint8_t)v;
}

static void twice(int *p, int x) { *p += x; *p *= 2; }
static void logv(int x) { sink(x); sink(x + 1); }
static void order(int *p, int a, int b) { sink(a); *p = b; }
static void ret(int *p) { return twice(p, 1); }
static void retcast(int *p) { return (void)(*p = 5); }
static void chk(unsigned i, unsigned n) { i < n ? (void)0 : die(i); }
static void last(unsigned i) { sink(i); die(i); }
static void pst(int a, int *p) { a += 3; *p = a; a = a * 2; *p += a; }
static void cst(int *p, int k) { *p = *p << k; *p |= k; }
static void outer(int *p) { twice(p, 2); logv(*p); }
static void rec(int *p, int n) { *p += n; n > 0 ? rec(p, n - 1) : (void)0; }
static void shadow(int *T) { *T = 1; T[0] += 2; }
static volatile int vol;
static void vread(void) { vol; vol = vol + 1; }
static void incs(int *p) { ++*p; (*p)++; -*p; }
/* not candidates */
static void decl(int *p) { int x = 2; *p = x; }
static void tdecl(int *p) { T x = 3; *p = x; }
static void lbl(int *p) { here: *p = 7; }
static void empty(int *p) { ; *p = 1; }
static void iff(int *p) { if (*p) *p = 0; }
static void retv(int *p) { *p = 9; return; }

#define TRY(name, call) do { \
        printf("%s\n", name); \
        if (!setjmp(env)) { call; } else printf("  left\n"); \
    } while (0)

void fill(uint8_t *m, pc_size n, uint32_t at) { put16(m, n, at, 0x1234); put16(m, n, at + 2, 0xabcd); }

/* (a byte at a time) */
static void dump(const uint8_t *m)
{
    int k;
    printf(" ");
    for (k = 0; k < 8; k++)
        printf(" %02x", m[k]);
    printf("\n");
}

/* an expansion's frame given back in a loop tested at the bottom: the
   condition's compound literal lives for the whole loop, so it is not
   given the space of the body's expansions (nor of the condition's or
   the increment's own), which the next pass writes; with and without
   -fopt-stackshare */
static void set(void *p, int c, int n) { memset(p, c, n); }
static int setv(void *p, int c, int n) { return memset(p, c, n) != 0; }
static int lit_do(void)
{
    int *p = 0, s = 0, i = 0;
    do {
        unsigned char big[64];
        set(big, 0x22, sizeof big);
        s += big[1] + (p ? p[0] + p[1] : 0);
    } while (++i < 4 && (p = (p ? p : (int[]){ 3, 4 })));
    return s;
}
static int lit_cond(void)
{
    int *p = 0, s = 0, i = 0;
    unsigned char big[64] = { 0 };
    do
        s += big[1] + (p ? p[0] + p[1] : 0);
    while (++i < 4 && setv(big, 0x22, sizeof big) && (p = (p ? p : (int[]){ 3, 4 })));
    return s;
}
static int lit_for(void)
{
    int *p = 0, s = 0, i;
    unsigned char big[64] = { 0 };
    for (i = 0; i < 4 && (p = (p ? p : (int[]){ 5, 6 })); set(big, 0x11, sizeof big), i++)
        s += p[0] + p[1] + big[2];
    return s;
}
static int lit_nested(void)
{
    int *p = 0, s = 0, i = 0, j;
    unsigned char big[64];
    do {
        for (j = 0; j < 2; j++)
            set(big, 0x10 + j, sizeof big);
        s += big[1] + (p ? p[0] + p[1] : 0);
    } while (++i < 4 && (p = (p ? p : (int[]){ 30, 40 })));
    return s;
}

int main(void)
{
    uint8_t m[8] = { 0 };
    unsigned i;
    int v = 1, w = 0;

    for (i = 0; i < 9; i += 3) {
        TRY("put16", put16(m, 8, i, (uint16_t)(0x0102 * (i + 1))));
        dump(m);
    }
    for (i = 2; i < 6; i += 2) {
        TRY("fill", fill(m, 7, i));
        dump(m);
    }
    twice(&v, 3);
    printf("twice %d\n", v);
    printf("logv\n");
    logv(v);
    printf("order\n");
    order(&w, next(), 7);
    printf("  w %d\n", w);
    ret(&v);
    retcast(&w);
    printf("ret %d %d\n", v, w);
    for (i = 0; i < 4; i++)
        TRY("chk", (chk(i, 3), printf("  ok %u\n", i)));
    TRY("last", (last(4), printf("  not reached\n")));
    pst(4, &w);
    printf("pst %d\n", w);
    w = 3;
    cst(&w, 3);
    printf("cst %d\n", w);
    printf("outer\n");
    outer(&v);
    printf("  %d\n", v);
    w = 0;
    rec(&w, 4);
    printf("rec %d\n", w);
    shadow(&w);
    printf("shadow %d\n", w);
    vread();
    vread();
    printf("vol %d\n", vol);
    incs(&w);
    printf("incs %d\n", w);
    decl(&v), tdecl(&w);
    printf("decl %d %d\n", v, w);
    lbl(&v), empty(&w);
    printf("lbl %d %d\n", v, w);
    iff(&v), retv(&w);
    printf("iff %d %d\n", v, w);
    printf("comma %d\n", (twice(&w, 1), w));
    printf("cond\n");
    w ? logv(1) : logv(2);
    !w ? logv(3) : logv(4);
    (void)twice(&w, 0);
    printf("loops %d %d %d %d\n", lit_do(), lit_cond(), lit_for(), lit_nested());
    printf("  %d\n", w);
    return 0;
}
