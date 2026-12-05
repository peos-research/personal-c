/* A register taken from values that cost less in a slot (PECC-OPTIMIZER.md
   "Register allocation", XA_EVICT): values read each round of a loop that
   calls, live through it (k1-k3), against each round's own values kept
   across its calls (v, a: denser, placed first, they would hold every
   callee-saved register); those placed again after, in another register or
   a slot. Each result checked against the same work done plainly */
#include <stdio.h>
#include <stdint.h>

static volatile int64_t sink;

__attribute__((noinline)) static int64_t step(int64_t a, int64_t b)
{
    sink = a ^ b;
    return a * 3 + b;
}

__attribute__((noinline)) static int64_t walk(const int64_t *t, int n, int64_t k1, int64_t k2, int64_t k3, int64_t k4, int64_t k5)
{
    int64_t acc = k4 - k5;
    for (int i = 0; i < n; i++) {
        int64_t v = t[i] + k1;
        if (v & k2)
            continue;
        /* (a and v: each round's, each kept across a call, denser than k1-k3) */
        int64_t a = step(v, k1);
        acc += step(a, k2) + k3;
        if (acc & k3)
            continue;
        acc ^= step(acc, k1) + k2 + k3 + a + v;
    }
    return acc;
}

static int64_t walk_plain(const int64_t *t, int n, int64_t k1, int64_t k2, int64_t k3, int64_t k4, int64_t k5)
{
    volatile int64_t vk1 = k1, vk2 = k2, vk3 = k3;
    int64_t acc = k4 - k5;
    for (int i = 0; i < n; i++) {
        int64_t v = t[i] + vk1;
        if (v & vk2)
            continue;
        int64_t a = v * 3 + vk1;
        acc += a * 3 + vk2 + vk3;
        if (acc & vk3)
            continue;
        acc ^= acc * 3 + vk1 + vk2 + vk3 + a + v;
    }
    return acc;
}

int main(void)
{
    int64_t t[201];
    int bad = 0;
    for (int i = 0; i < 201; i++)
        t[i] = (int64_t)i * 2654435761u % 1000 - 300;
    for (int r = 0; r < 20; r++) {
        int64_t a = walk(t, 200 - r, r, r * 7 - 3, r * 11, 100 - r, r * r);
        int64_t b = walk_plain(t, 200 - r, r, r * 7 - 3, r * 11, 100 - r, r * r);
        if (a != b) {
            printf("round %d: %lld, want %lld\n", r, (long long)a, (long long)b);
            bad++;
        }
    }
    printf(bad ? "evict: %d wrong\n" : "evict: ok\n", bad);
    return 0;
}
