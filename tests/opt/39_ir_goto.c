/* The IR on an interpreter's loop (PECC-IR.md IR.17): computed gotos
   through a table of label addresses and through addresses in the code,
   alloca, values returned as a struct of two words by small helpers,
   structs passed on the stack, and a function whose labels' addresses are
   taken twice at the same place */
#include <stdio.h>
#include <string.h>
#include <alloca.h>

typedef struct { union { int i; void *p; double d; } u; long tag; } V;

static inline V mk(int v) { return (V){ .u.i = v, .tag = 0 }; }
static inline V mkd(double d) { return (V){ .u.d = d, .tag = 7 }; }
static inline V dup(V v)
{
    if (v.tag < -8)
        ((int *)v.u.p)[0]++;
    return v;
}

/* many arguments: the last structs go on the stack */
static __attribute__((noinline)) long sum6(V a, V b, V c, V d, V e, V f, int k)
{
    return a.u.i + b.u.i * 2 + c.u.i * 3 + d.u.i * 5 + e.u.i * 7 + f.u.i * 11 + k
        + a.tag + b.tag + c.tag + d.tag + e.tag + f.tag;
}

enum { PUSH, ADD, MUL, DUP, JNZ, DEC, HALT, SWAP, CALL, PUSHD, NOPS };

static long run(const unsigned char *pc, int depth, int *count)
{
    static const void *const table[] = { &&op_push, &&op_add, &&op_mul, &&op_dup, &&op_jnz,
                                         &&op_dec, &&op_halt, &&op_swap, &&op_call, &&op_pushd };
    V *sp, *stack = alloca(64 * sizeof *stack);
    long acc = 0;
    int refs = 0;
    sp = stack;
#define NEXT goto *table[*pc++]
    NEXT;
op_push:
    *sp++ = mk((signed char)*pc++);
    NEXT;
op_pushd:
    *sp++ = mkd(*pc++ * 0.5);
    NEXT;
op_add:
    sp--;
    sp[-1] = mk(sp[-1].u.i + sp[0].u.i);
    NEXT;
op_mul:
    sp--;
    sp[-1] = mk(sp[-1].u.i * sp[0].u.i);
    NEXT;
op_dup:
    sp[0] = dup(sp[-1]);
    sp++;
    NEXT;
op_jnz: {
        int off = (signed char)*pc++;
        if (sp[-1].u.i)
            pc += off;
    }
    NEXT;
op_dec:
    sp[-1].u.i--;
    acc++;
    (*count)++;
    NEXT;
op_swap: {
        V t = sp[-1];
        sp[-1] = sp[-2];
        sp[-2] = t;
    }
    NEXT;
op_call: {
        char *scratch = alloca(32 + *pc);
        memset(scratch, *pc, 32 + *pc);
        acc += sum6(sp[-1], sp[-1], mk(scratch[3]), mk(2), mk(3), sp[-1], *pc++);
        if (depth > 0) {
            static const unsigned char inner[] = { PUSH, 3, DEC, JNZ, (unsigned char)-3, HALT };
            acc += run(inner, depth - 1, count);
        }
    }
    NEXT;
op_halt:
    if (sp > stack + 1 && sp[-2].tag == 7)
        acc += (long)(sp[-2].u.d * 4);
    return sp[-1].u.i * 1000 + acc + refs;
}

/* an address in the code (no table), two labels at one place */
static int pick(int x)
{
    void *l = x > 1 ? &&two : x ? &&one : &&also;
    char *buf = alloca(x + 16);
    memset(buf, x, x + 16);
    goto *l;
one:
    return buf[x] + 1;
two:
also:
    return buf[0] + 2;
}

/* a state machine whose next state is kept in a variable across a loop */
static int machine(const char *s)
{
    void *st = &&start;
    int words = 0, letters = 0;
    for (;; s++) {
        goto *st;
    start:
        if (!*s)
            break;
        if (*s != ' ') {
            letters++;
            words++;
            st = &&inword;
        }
        continue;
    inword:
        if (!*s)
            break;
        if (*s == ' ')
            st = &&start;
        else
            letters++;
    }
    return words * 100 + letters;
}

int main(void)
{
    static const unsigned char prog[] = {
        PUSHD, 5, PUSH, 1, PUSH, 20, DEC, JNZ, (unsigned char)-3, SWAP,
        PUSH, 3, MUL, DUP, CALL, 4, SWAP, HALT
    };
    long r = 0;
    int i, count = 0;
    int ref = 41;
    V v = { .u.p = &ref, .tag = -9 };
    for (i = 0; i < 100; i++)
        r += run(prog, i % 3, &count);
    v = dup(dup(v));
    printf("%ld %d %d %d %d %d\n", r, count, pick(0), pick(1), pick(2), ref);
    printf("%d %d\n", machine("one  two three "), machine(""));
    printf("%ld\n", sum6(mk(1), mk(2), mk(3), mk(4), mk(5), mk(6), 7) + v.tag);
    return 0;
}
