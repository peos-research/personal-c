/* A computed goto's dispatch at every handler (PECC-OPTIMIZER.md
   "irdispatch", "irsink"): a small interpreter whose handlers end in
   goto *tbl[*pc++], as QuickJS's JS_CallInternal. With irdispatch each
   handler makes its own jmp *(table, index, 8); two ways that join before
   the dispatch (op_abs, op_jz) each a copy of it; two labels on one
   handler (op_inc, op_inc2) one address. Every result checked against
   the same program run by an if chain (no switch: no other indirect
   jump in this file, code.rc counts them) */
#include <stdio.h>
#include <stdint.h>

enum { OP_PUSH, OP_ADD, OP_SUB, OP_MUL, OP_ABS, OP_INC, OP_INC2, OP_DUP, OP_SWAP, OP_JZ, OP_JMP, OP_HALT };

__attribute__((noinline)) static int64_t run(const uint8_t *code, int64_t *stack)
{
    static void *const tbl[] = { &&op_push, &&op_add, &&op_sub, &&op_mul, &&op_abs, &&op_inc, &&op_inc2,
                                 &&op_dup, &&op_swap, &&op_jz, &&op_jmp, &&op_halt };
    const uint8_t *pc = code;
    int64_t *sp = stack;
#define NEXT goto *tbl[*pc++]
    NEXT;
op_push:
    *sp++ = (int8_t)*pc++;
    NEXT;
op_add:
    sp[-2] += sp[-1];
    sp--;
    NEXT;
op_sub:
    sp[-2] -= sp[-1];
    sp--;
    NEXT;
op_mul:
    sp[-2] *= sp[-1];
    sp--;
    NEXT;
op_abs:
    if (sp[-1] < 0)
        sp[-1] = -sp[-1];
    else
        sp[-1] += 1;
    NEXT;
op_inc:
op_inc2:
    sp[-1]++;
    NEXT;
op_dup:
    *sp = sp[-1];
    sp++;
    NEXT;
op_swap: {
        int64_t t = sp[-1];
        sp[-1] = sp[-2];
        sp[-2] = t;
        NEXT;
    }
op_jz:
    if (*--sp == 0)
        pc += (int8_t)*pc;
    pc++;
    NEXT;
op_jmp:
    pc += (int8_t)*pc;
    pc++;
    NEXT;
op_halt:
    return sp > stack ? sp[-1] : 0;
#undef NEXT
}

/* the same program, one instruction at a time */
__attribute__((noinline)) static int64_t plain(const uint8_t *code, int64_t *stack)
{
    const uint8_t *pc = code;
    int64_t *sp = stack, t;
    for (;;) {
        int op = *pc++;
        if (op == OP_PUSH)
            *sp++ = (int8_t)*pc++;
        else if (op == OP_ADD)
            sp[-2] += sp[-1], sp--;
        else if (op == OP_SUB)
            sp[-2] -= sp[-1], sp--;
        else if (op == OP_MUL)
            sp[-2] *= sp[-1], sp--;
        else if (op == OP_ABS)
            sp[-1] = sp[-1] < 0 ? -sp[-1] : sp[-1] + 1;
        else if (op == OP_INC || op == OP_INC2)
            sp[-1]++;
        else if (op == OP_DUP)
            *sp = sp[-1], sp++;
        else if (op == OP_SWAP)
            t = sp[-1], sp[-1] = sp[-2], sp[-2] = t;
        else if (op == OP_JZ) {
            if (*--sp == 0)
                pc += (int8_t)*pc;
            pc++;
        } else if (op == OP_JMP)
            pc += (int8_t)*pc + 1;
        else
            return sp > stack ? sp[-1] : 0;
    }
}

int main(void)
{
    /* acc = 1; n = 20; while (n) { acc = abs(acc * 3 - 50) (+ 1 when not
       negative); n-- }; acc */
    static const uint8_t loop[] = {
        OP_PUSH, 1, OP_PUSH, 20,                  /* acc n */
        /* 4: */ OP_DUP, OP_JZ, 15,               /* acc n; n == 0: to 22 */
        OP_SWAP, OP_PUSH, 3, OP_MUL, OP_PUSH, 50, OP_SUB, OP_ABS, /* n acc' */
        OP_SWAP, OP_PUSH, -2, OP_ADD, OP_INC2,    /* acc' n-1 */
        OP_JMP, -18,                              /* to 4 */
        /* 22: */ OP_ADD, OP_HALT,
    };
    static const uint8_t mix[] = {
        OP_PUSH, -7, OP_ABS, OP_INC, OP_PUSH, 5, OP_ABS, OP_MUL, OP_INC2, OP_DUP, OP_ADD, OP_PUSH, 0, OP_JZ, 1,
        OP_INC, OP_PUSH, 2, OP_SUB, OP_HALT,
    };
    const uint8_t *progs[] = { loop, mix };
    int64_t s1[64], s2[64];
    int i;
    for (i = 0; i < 2; i++) {
        int64_t a = run(progs[i], s1), b = plain(progs[i], s2);
        printf("%lld %s\n", (long long)a, a == b ? "same" : "differs");
    }
    return 0;
}
