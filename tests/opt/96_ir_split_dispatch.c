/* Values across calls in an interpreter (PECC-IR.md IR.13, phase JI): in a
   function with a computed goto's dispatch, a value a handler makes may
   stay in a caller-saved register across up to eight calls on its slow
   paths, stored before each and loaded after, also when it is a group (a
   value two branches make, joined); the interpreter's state, live through
   the dispatch, is not split; a value made before a loop in a handler and
   kept across a call inside that loop is not split either (the call comes
   round without the value being made again) */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static volatile int sink;

/* writes every caller-saved register it can */
__attribute__((noinline)) static int64_t slow(int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f)
{
    int64_t r = a * 3 + b * 5 + c * 7 + d * 11 + e * 13 + f * 17;
    char buf[64];
    memset(buf, (int)r, sizeof buf);
    sink = buf[(r & 63)];
    return r;
}

__attribute__((noinline)) static double fslow(double a, double b)
{
    sink = (int)a;
    return a * 0.5 + b;
}

typedef struct { int64_t lo, hi; } V;

enum { OP_LOCAL, OP_ARG, OP_ADD, OP_FADD, OP_LOOP, OP_RET };

static int64_t run(const uint8_t *pc, V *var_buf, V *arg_buf, int n)
{
    static void *tbl[] = { &&op_local, &&op_arg, &&op_add, &&op_fadd, &&op_loop, &&op_ret };
    int64_t acc = 0, steps = 0, s1 = n, s2 = n * 3, s3 = 7, s4 = -n, s5 = 11;
    double facc = 1.0;
    goto *tbl[*pc++];

op_local:
op_arg: {
        int idx = pc[0], kind = pc[-1];
        V obj;
        int64_t extra = pc[1] * 1000 + kind;
        pc += 2;
        if (kind == OP_ARG)
            obj = arg_buf[idx];
        else
            obj = var_buf[idx];
        if (obj.hi & 1) {
            /* slow path: obj and extra kept across the calls */
            int64_t r = slow(obj.lo, obj.hi, extra, acc, steps, n);
            if (r & 2)
                r += slow(r, obj.lo, extra, 1, 2, 3);
            acc += r + obj.lo + obj.hi + extra;
        } else {
            acc += obj.lo * 2 + obj.hi + extra;
        }
        s1 += s2 ^ steps; s3 ^= s4 + acc; s5 += s1 & 15;
        steps++;
        goto *tbl[*pc++];
    }
op_add: {
        int64_t a = pc[0], b = pc[1];
        pc += 2;
        if (acc & 4) {
            int64_t t = a * b + acc;
            acc = slow(t, a, b, 0, 0, 0) ^ t ^ a ^ b;
        } else
            acc += a + b;
        s2 += s3 - s5; s4 ^= s1;
        steps++;
        goto *tbl[*pc++];
    }
op_fadd: {
        double x = pc[0] * 0.25, y = facc + x;
        pc += 1;
        if (pc[0] != OP_RET && ((int64_t)y & 1))
            facc = fslow(y, x) + x + y;
        else
            facc = y + x;
        steps++;
        goto *tbl[*pc++];
    }
op_loop: {
        int64_t made = acc * 7 + pc[0];
        int k;
        pc += 1;
        for (k = 0; k < 3; k++)
            acc += slow(made, k, acc, 0, 0, 0) + made;
        steps++;
        goto *tbl[*pc++];
    }
op_ret:
    return acc + steps * 1000003 + (int64_t)(facc * 1000) + s1 * 3 + s2 * 5 + s3 * 7 + s4 * 11 + s5 * 13;
}

int main(void)
{
    V vars[4] = { { 3, 4 }, { 5, 7 }, { -9, 10 }, { 100, 1 } };
    V args[4] = { { 11, 13 }, { -2, 2 }, { 8, 6 }, { 1, 3 } };
    uint8_t prog[256];
    int i, p = 0;
    for (i = 0; i < 40; i++) {
        prog[p++] = (uint8_t)(i % 2 ? OP_ARG : OP_LOCAL);
        prog[p++] = (uint8_t)(i % 4);
        prog[p++] = (uint8_t)(i % 7);
        if (i % 3 == 0) {
            prog[p++] = OP_ADD;
            prog[p++] = (uint8_t)i;
            prog[p++] = (uint8_t)(i * 3);
        }
        if (i % 5 == 0) {
            prog[p++] = OP_FADD;
            prog[p++] = (uint8_t)i;
        }
        if (i % 11 == 0) {
            prog[p++] = OP_LOOP;
            prog[p++] = (uint8_t)i;
        }
    }
    prog[p++] = OP_RET;
    printf("%lld\n", (long long)run(prog, vars, args, 4));
    printf("%lld\n", (long long)run(prog + 3, args, vars, 9));
    return 0;
}
