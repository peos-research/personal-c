/* -fopt-ir: loads of read-only data folded (ir_fold_rodata) only where
   the bytes are final: a const table indexed by constants, a pointer
   table (relocations: never folded), and a tentative definition read
   before the definition that gives it its value */
#include <stdio.h>

static const char *const name;      /* tentative: zeros until below */
static const unsigned char sched[2][4] = { { 3, 1, 2, 0 }, { 0, 2, 1, 3 } };
static const char *const words[3] = { "zero", "one", "two" };
static const long long big = 0x1122334455667788ll;

static const char *__attribute__((noinline)) get_name(void) { return name; }

static unsigned __attribute__((noinline)) pick(const unsigned *m, int round)
{
    const unsigned char *s = sched[round];
    return m[s[0]] * 1000 + m[s[1]] * 100 + m[s[2]] * 10 + m[s[3]];
}

static const char *const name = "defined later";

int main(void)
{
    unsigned m[4] = { 1, 2, 3, 4 };
    printf("%s\n", get_name());
    printf("%u %u\n", pick(m, 0), pick(m, 1));
    printf("%s %s\n", words[1], words[2]);
    printf("%llx %d\n", big, (int)(big >> 56));
    return 0;
}
