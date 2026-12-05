/* A leaf without a frame (-fopt-irleaf) faults; the signal handler's
   backtrace (glibc's, by the .eh_frame) must go through it to its caller
   and on to main: the leaf's CFI says its return address is at rsp
   throughout (no push %rbp). Each address is named by the function of
   this file that starts last at or before it. The expected output is
   gcc's (its leaf has no frame either). LINUX ONLY */
#include <execinfo.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

__attribute__((noinline)) void leaf_store(volatile int *p, int v) { *p = v * 3; }
__attribute__((noinline)) void the_caller(volatile int *p)
{
    leaf_store(p, 5);
    leaf_store(p + 1, 7);
}
static void handler(int sig);
int main(int argc, char **argv);

static const char *name_of(uintptr_t a)
{
    static const struct { const char *name; uintptr_t at; } *best, fns[4] = {
        { "leaf_store", 0 }, { "the_caller", 0 }, { "handler", 0 }, { "main", 0 } };
    static uintptr_t at[4];
    int i;
    at[0] = (uintptr_t)leaf_store, at[1] = (uintptr_t)the_caller, at[2] = (uintptr_t)handler, at[3] = (uintptr_t)main;
    best = NULL;
    uintptr_t b = 0;
    for (i = 0; i < 4; i++)
        if (at[i] <= a && at[i] >= b && a - at[i] < 4096)
            best = &fns[i], b = at[i];
    return best ? best->name : "?";
}

static void handler(int sig)
{
    void *pc[32];
    int n = backtrace(pc, 32), i, k = -1;
    (void)sig;
    for (i = 0; i < n && k < 0; i++)
        if (name_of((uintptr_t)pc[i])[0] == 'l')
            k = i;
    if (k < 0) {
        printf("no leaf_store in the backtrace\n");
        _exit(1);
    }
    for (i = k; i < n && i < k + 3; i++)
        printf("%s\n", name_of((uintptr_t)pc[i]));
    fflush(stdout);
    _exit(0);
}

int main(int argc, char **argv)
{
    (void)argv;
    signal(SIGSEGV, handler);
    the_caller(argc > 5 ? malloc(8) : NULL);
    return 1;
}
