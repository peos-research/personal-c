/* __builtin_expect read (-fopt-irhint, phase JI): the blocks only an
   unlikely way reaches are laid out last (to .text.unlikely when large
   enough); likely and unlikely tests, ! around them, && and || with a
   hinted operand, ?:, loops, a hint that is wrong at run time, a
   computed goto's handlers with unlikely slow paths, a hint on a value
   that is not a comparison, and a constant hint */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

#define likely(x) __builtin_expect(!!(x), 1)
#define unlikely(x) __builtin_expect(!!(x), 0)

static volatile int sink;

__attribute__((noinline)) static int64_t slow(int64_t a, int64_t b)
{
    char buf[48];
    memset(buf, (int)a, sizeof buf);
    sink = buf[b & 31];
    return a * 7 - b;
}

__attribute__((noinline)) static int64_t branches(const int *v, int n)
{
    int64_t s = 0;
    for (int i = 0; i < n; i++) {
        int x = v[i];
        if (unlikely(x < 0)) {
            s += slow(x, i) + slow(i, x);
            if (x < -100)
                s ^= 0x5555;
            continue;
        }
        if (likely(x & 1))
            s += x * 3;
        else
            s -= x;
        if (!unlikely(x > 50))      /* ! around a hint: likely */
            s += 1;
        else
            s += slow(x, 50);
        if (likely(x != 7) && unlikely(x == 9))
            s += slow(9, i);
        if (unlikely(x == 3) || likely(x != 4))
            s += 2;
        s += likely(x > 10) ? x : -x;
        if (__builtin_expect(x, 0))  /* a value, not a comparison */
            s += 5;
        if (__builtin_expect(x == 5, 1))  /* wrong at run time mostly */
            s += slow(x, 5);
    }
    if (__builtin_expect(1, 0))     /* a constant: no branch at all */
        s += 11;
    return s;
}

enum { OP_ADD, OP_CHK, OP_RET };

__attribute__((noinline)) static int64_t interp(const uint8_t *pc, int64_t acc)
{
    static void *tbl[] = { &&op_add, &&op_chk, &&op_ret };
    goto *tbl[*pc++];
op_add: {
        int64_t k = *pc++;
        if (unlikely(k > 200)) {
            acc = slow(acc, k) + slow(k, acc);
            acc ^= k << 3;
        } else
            acc += k;
        goto *tbl[*pc++];
    }
op_chk: {
        int64_t k = *pc++;
        if (likely(acc % 7 != (int64_t)k))
            acc += 1;
        else {
            acc = slow(acc, 3) * 2 + slow(3, acc);
            acc -= k;
        }
        goto *tbl[*pc++];
    }
op_ret:
    return acc;
}

int main(void)
{
    int v[64];
    uint8_t prog[200];
    int i, p = 0;
    for (i = 0; i < 64; i++)
        v[i] = (i * 37) % 131 - 20;
    for (i = 0; i < 60; i++) {
        prog[p++] = (uint8_t)(i % 3 ? OP_ADD : OP_CHK);
        prog[p++] = (uint8_t)((i * 53) % 256);
    }
    prog[p++] = OP_RET;
    printf("%lld\n", (long long)branches(v, 64));
    printf("%lld\n", (long long)interp(prog, 1));
    return 0;
}
