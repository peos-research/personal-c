/* Personal C's run time (PERSONALC.md 4.7, 5.7, 6): what the C that
 * pecc writes calls. pecc's prelude declares the same; this header is the
 * run time's own and its tests'. */
#ifndef PCRT_H
#define PCRT_H

typedef __SIZE_TYPE__ pc_size;

/* checks (pcrt.c) */
_Noreturn void pc_fail(const char *file, unsigned at, const char *what, pc_size a, pc_size b);
_Noreturn void pc_oob(const char *file, unsigned at, pc_size i, pc_size n);
_Noreturn void pc_oob_chain(const char *file, const unsigned char *tab, pc_size x, pc_size n);   /* pecc -fopt-irjoin */
_Noreturn void pc_stop(const char *file, unsigned at, const char *what);
const char *pc_cstr(const char *p, pc_size n, const char *file, unsigned at);
int pc_eprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
int pc_compare(const void *a, pc_size an, const void *b, pc_size bn);
void *pc_alloc(pc_size size, pc_size n);
void pc_free(void *p);
#ifdef PC_RT_COUNT
pc_size pc_live(void);
#endif

/* threads (pcrt_threads.c). A lock is one 32-bit word, 0 unlocked
 * and a condition variable two, 0 ready:
 * zeroed memory is ready, nothing to set up or tear down. The types are
 * pecc's prelude's too, under the same guard. */
#ifndef PC_SYNC_TYPES
#define PC_SYNC_TYPES
typedef struct { unsigned int word; } pc_mutex;
typedef struct { unsigned int seq, waiters; } pc_cond;
typedef struct pc_thread pc_thread;
#endif
void pc_mutex_lock(pc_mutex *m);
void pc_mutex_unlock(pc_mutex *m);

void pc_cond_wait(pc_cond *c, pc_mutex *m);     /* may wake without a signal */
void pc_cond_signal(pc_cond *c);
void pc_cond_broadcast(pc_cond *c);

/* fn(arg) on a thread of its own; NULL when it could not start (the
 * thread limit, no memory), arg untouched then. pc_join waits,
 * frees t and gives fn's return. */
pc_thread *pc_spawn(int (*fn)(void *), void *arg);
int pc_join(pc_thread *t);
#ifdef PC_RT_COUNT
void pc_spawn_fail_next(int n);     /* tests: the next n pc_spawn calls give NULL */
#endif

/* shared blocks: a count in front of the object (4.6). pc_share copies
 * size bytes of obj into a new block with the count 1 and gives the
 * copy's address (NULL without memory); pc_share_add makes one more owner
 * (an overflowing count is a failed check); pc_share_release one fewer,
 * 1 when it was the last: the caller then drops the object's fields and
 * calls pc_share_free. */
void *pc_share(const void *obj, pc_size size);
void pc_share_add(void *obj);
int pc_share_release(void *obj);
void pc_share_free(void *obj);

#endif
