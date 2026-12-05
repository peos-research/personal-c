/* Personal C's run time (PERSONALC.md 4.7, 6): what the C that pecc
 * writes calls. Linked into every program with Personal C in it; threads,
 * locks and shared blocks are pcrt_threads.c, an object of their own.
 *
 * A failed check stops the program with the file, line and check in its
 * message (stderr), by abort(). */
#include <stddef.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


#include "pcrt.h"

/* file: the source's name (one string per file); at: its line << 12 |
 * column, a number in the code instead of a string per check */
_Noreturn void pc_fail(const char *file, unsigned at, const char *what, pc_size a, pc_size b)
{
    fflush(stdout);                                 /* what the program printed first comes first */
    fprintf(stderr, "%s:%u:%u: %s (%zu, length %zu)\n", file, at >> 12, at & 0xfff, what, (size_t)a,
            (size_t)b);
    fflush(stderr);
    abort();
}

#ifdef PC_RT_COUNT
#include <stdatomic.h>
/* allocations not yet released (pc_live), for tests: counted atomically,
 * any thread may allocate and release (PERSONALC.md PC10) */
static _Atomic pc_size live;
#define COUNT(d) atomic_fetch_add_explicit(&live, (pc_size)(d), memory_order_relaxed)
#else
#define COUNT(d) ((void)0)
#endif

/* A check with nothing to report but what failed (a call through a NULL
 * function pointer, arithmetic without a defined result). */
_Noreturn void pc_stop(const char *file, unsigned at, const char *what)
{
    fflush(stdout);
    fprintf(stderr, "%s:%u:%u: %s\n", file, at >> 12, at & 0xfff, what);
    fflush(stderr);
    abort();
}

/* eprintf (stdio.ph): printf to stderr, stdout flushed first so the two
 * come out in the order the program wrote them. A FILE * is no value safe
 * code holds; this is its way to stderr (4.11). */
int pc_eprintf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fflush(stdout);
    int n = vfprintf(stderr, fmt, ap);
    va_end(ap);
    return n;
}


/* compare(a, b) (4.4): the bytes in memcmp's order, then the shorter one
 * first; -1, 0 or 1. */
int pc_compare(const void *a, pc_size an, const void *b, pc_size bn)
{
    int r = memcmp(a, b, an < bn ? an : bn);
    if (r)
        return r < 0 ? -1 : 1;
    return an < bn ? -1 : an > bn;
}

/* A C string made of n characters at p: a NUL among them, so a C function
 * reading up to it stays inside; none stops the program (4.11). */
const char *pc_cstr(const char *p, pc_size n, const char *file, unsigned at)
{
    if (!n || !memchr(p, 0, n))
        pc_stop(file, at, "a string without a NUL given where C reads up to one");
    return p;
}

/* An index i past a length n: the in-line check's failure (pecc writes
 * *(i < s.len ? (void)0 : (void)pc_oob(...), &s.ptr[i]), a call only when
 * it fails). */
_Noreturn void pc_oob(const char *file, unsigned at, pc_size i, pc_size n)
{
    pc_fail(file, at, "index out of range", i, n);
}

/* n values of size bytes, zeroed; NULL when there is no memory (or n *
 * size does not fit). Zero values are a valid empty allocation, not NULL.
 * Thread-safe: calloc and free are libc's (locked), the count atomic. */
void *pc_alloc(pc_size size, pc_size n)
{
    if (size && n > SIZE_MAX / size)
        return NULL;
    void *p = calloc(n ? n : 1, size ? size : 1);
    if (p)
        COUNT(1);
    return p;
}

void pc_free(void *p)
{
    if (p)
        COUNT(-1);
    free(p);
}

#ifdef PC_RT_COUNT
/* how many of pc_alloc's allocations are not released: the tests' check
 * that every owned value is released (built with -DPC_RT_COUNT only) */
pc_size pc_live(void)
{
    return atomic_load_explicit(&live, memory_order_relaxed);
}
#endif
