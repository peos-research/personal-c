/* The run time's threads, locks and shared blocks (PERSONALC.md 5.7), as
 * the C pecc writes uses them: a counter under a lock, a queue on a
 * condition variable, spawn and join's return values, shared blocks owned
 * by many threads at once, every allocation released (pc_live). Run under
 * ThreadSanitizer too (tests/run.sh). */
#include <stdio.h>

#include "pcrt.h"

#define THREADS 4
#define ROUNDS 100000

/* ---- a counter under a lock: the exact total -------------------------------------------- */

static struct {
    pc_mutex lock;
    long count;
} counter;

static int add(void *arg)
{
    (void)arg;
    for (int i = 0; i < ROUNDS; i++) {
        pc_mutex_lock(&counter.lock);
        counter.count++;
        pc_mutex_unlock(&counter.lock);
    }
    return 0;
}

/* ---- a queue on a condition variable: every item once, in order --------------------------- */

#define ITEMS 20000
#define SLOTS 8

static struct {
    pc_mutex lock;
    pc_cond changed;    /* an item put or taken */
    int item[SLOTS];
    unsigned head, n;
} queue;

static int produce(void *arg)
{
    (void)arg;
    for (int i = 1; i <= ITEMS; i++) {
        pc_mutex_lock(&queue.lock);
        while (queue.n == SLOTS)
            pc_cond_wait(&queue.changed, &queue.lock);
        queue.item[(queue.head + queue.n++) % SLOTS] = i;
        pc_cond_broadcast(&queue.changed);
        pc_mutex_unlock(&queue.lock);
    }
    return 0;
}

/* the sum of the items, -1 if one came out of order */
static int consume(void *arg)
{
    (void)arg;
    int sum = 0, last = 0;
    for (int i = 0; i < ITEMS; i++) {
        pc_mutex_lock(&queue.lock);
        while (queue.n == 0)
            pc_cond_wait(&queue.changed, &queue.lock);
        int v = queue.item[queue.head];
        queue.head = (queue.head + 1) % SLOTS;
        queue.n--;
        pc_cond_signal(&queue.changed);
        pc_mutex_unlock(&queue.lock);
        if (v != last + 1)
            return -1;
        last = v;
        sum = (sum + v) % 1000003;
    }
    return sum;
}

/* ---- spawn and join: each thread's own return ---------------------------------------------- */

static int twice(void *arg)
{
    return 2 * *(int *)arg;
}

/* ---- shared blocks: owners on many threads, the last frees ------------------------------- */

struct block {
    int value;          /* read-only once shared */
};

static int drops;      /* how many blocks were freed (under counter.lock) */

static void release(struct block *b)
{
    if (pc_share_release(b)) {
        pc_mutex_lock(&counter.lock);
        drops++;
        pc_mutex_unlock(&counter.lock);
        pc_share_free(b);
    }
}

/* given an owner of each of the blocks: makes more and lets them go, in
 * an order of its own, reading the blocks; then lets its own go (the last
 * owner of a block may be any thread) */
static int owner(void *arg)
{
    struct block **blocks = arg;
    long sum = 0;
    for (int round = 0; round < 1000; round++) {
        for (int i = 0; i < 8; i++)
            pc_share_add(blocks[i]);
        for (int i = 0; i < 8; i++)
            sum += blocks[i]->value;
        for (int i = 0; i < 8; i++)
            release(blocks[(i * 3 + round) % 8]);
    }
    for (int i = 0; i < 8; i++)
        release(blocks[i]);
    return (int)(sum % 1000003);
}

static struct block *blocks_of[THREADS][8];

int main(void)
{
    pc_thread *t[THREADS];

    for (int i = 0; i < THREADS; i++)
        t[i] = pc_spawn(add, NULL);
    for (int i = 0; i < THREADS; i++)
        if (!t[i] || pc_join(t[i]) != 0)
            return 1;
    printf("counter %ld\n", counter.count);

    pc_thread *p = pc_spawn(produce, NULL), *c = pc_spawn(consume, NULL);
    if (!p || !c)
        return 1;
    int sum = pc_join(c);
    printf("queue %d %d (%d)\n", pc_join(p), sum, (int)((long)ITEMS * (ITEMS + 1) / 2 % 1000003));

    int arg[THREADS];
    for (int i = 0; i < THREADS; i++) {
        arg[i] = i + 1;
        t[i] = pc_spawn(twice, &arg[i]);
    }
    printf("join");
    for (int i = 0; i < THREADS; i++)
        printf(" %d", t[i] ? pc_join(t[i]) : -1);
    printf("\n");

    /* eight blocks, each owned by main and every thread; main lets its
     * owners go while the threads run */
    struct block *blocks[8];
    for (int i = 0; i < 8; i++) {
        struct block b = { .value = i + 1 };
        blocks[i] = pc_share(&b, sizeof b);
        if (!blocks[i])
            return 1;
    }
    for (int i = 0; i < THREADS; i++)
        for (int j = 0; j < 8; j++) {
            pc_share_add(blocks[j]);
            blocks_of[i][j] = blocks[j];
        }
    for (int i = 0; i < THREADS; i++)
        t[i] = pc_spawn(owner, blocks_of[i]);
    for (int j = 0; j < 8; j++)
        release(blocks[j]);
    printf("shared");
    for (int i = 0; i < THREADS; i++) {
        if (!t[i])
            return 1;
        printf(" %d", pc_join(t[i]));
    }
    printf(", %d freed, live %zu\n", drops, (size_t)pc_live());
    return 0;
}
