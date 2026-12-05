/* OPTI_INLINE's size measure (pecc, phase TO, inl_cold in
   peccgen.c): with -fopt-inlinecalls, -fopt-noreturn and -fopt-cold, the
   tokens of a conditional's third operand that is a noreturn call (the
   code -fopt-cold puts after the function) do not count against
   INL_MAXTOK. pecc's accessors (the resolver's get16, get32: two and four
   checks, 130 and 268 tokens, 66 and 138 of them on the common path), a
   six-check one that stays a call, and the shapes that look like such a
   call but are not one (counted as before): a call with more after it,
   GNU's `x ?: f()`, a call in parentheses, nested conditionals, arguments
   with parentheses and conditionals. The indexes fall outside too (the
   noreturn functions leave by longjmp; the attribute, not _Noreturn, which
   glibc's headers define away for pecc's default C99). The output is gcc's;
   code.sh checks which calls are expanded. */
#include <stdio.h>
#include <setjmp.h>
#include <stdint.h>

typedef __SIZE_TYPE__ pc_size;
static jmp_buf env;
static const char pc_f0[] = "dns.pc";
#define PC_AT(line, col) ((unsigned)(line) << 12 | (unsigned)(col))

__attribute__((noreturn)) void pc_oob(const char *f, unsigned at, pc_size i, pc_size n)
{
    printf("  oob %s %u:%u: %lu of %lu\n", f, at >> 12, at & 4095,
           (unsigned long)i, (unsigned long)n);
    longjmp(env, 1);
}
__attribute__((noreturn)) unsigned die(unsigned x) { printf("  die %u\n", x); longjmp(env, 2); }

/* pecc's lowering of the resolver's get16 and get32 */
static uint16_t get16(const uint8_t *pc_p_m, pc_size pc_n_m, uint32_t at)
{
return (uint16_t)( (*((pc_size)(at ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(32, 24), (at ),  pc_n_m ), & pc_p_m [(at )])) << 8 | (*((pc_size)(at + 1 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(32, 37), (at + 1 ),  pc_n_m ), & pc_p_m [(at + 1 )])));
}
static uint32_t get32(const uint8_t *pc_p_m, pc_size pc_n_m, uint32_t at)
{
return (uint32_t) (*((pc_size)(at ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(37, 23), (at ),  pc_n_m ), & pc_p_m [(at )])) << 24 | (uint32_t) (*((pc_size)(at + 1 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(37, 47), (at + 1 ),  pc_n_m ), & pc_p_m [(at + 1 )])) << 16 | (uint32_t) (*((pc_size)(at + 2 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(37, 75), (at + 2 ),  pc_n_m ), & pc_p_m [(at + 2 )])) << 8 | (*((pc_size)(at + 3 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(37, 92), (at + 3 ),  pc_n_m ), & pc_p_m [(at + 3 )]));
}
/* six checks: about 200 tokens on the common path, a call */
static uint64_t get48(const uint8_t *pc_p_m, pc_size pc_n_m, uint32_t at)
{
return (uint64_t) get16(pc_p_m, pc_n_m, at) << 32 | (uint64_t) (*((pc_size)(at + 2 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(40, 1), (at + 2 ),  pc_n_m ), & pc_p_m [(at + 2 )])) << 24 | (uint64_t) (*((pc_size)(at + 3 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(40, 2), (at + 3 ),  pc_n_m ), & pc_p_m [(at + 3 )])) << 16 | (uint64_t) (*((pc_size)(at + 4 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(40, 3), (at + 4 ),  pc_n_m ), & pc_p_m [(at + 4 )])) << 8 | (*((pc_size)(at + 5 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(40, 4), (at + 5 ),  pc_n_m ), & pc_p_m [(at + 5 )])) | (uint64_t) (*((pc_size)(at + 1 ) <  pc_n_m  ? (void)0 : (void)pc_oob(pc_f0, PC_AT(40, 5), (at + 1 ),  pc_n_m ), & pc_p_m [(at + 1 )])) << 40;
}
/* the index form, p[c ? i : f(...)]: the second's call is cold, the
   first's (a comma after it) and the third's (a conditional in its
   arguments) are not */
static unsigned pair(const uint8_t *p, pc_size n, unsigned i)
{ return p[(pc_size)(i) < n ? (pc_size)(i) : (pc_size)(die(i), 0)] + p[(pc_size)(i + 1) < n ? (pc_size)(i + 1) : die(i + 1)] + p[(pc_size)(i + 2) < n ? (pc_size)(i + 2) : die(i + 2 + (i > 7 ? 100 : 200))]; }
/* not a third operand that is only the call: counted, still right */
static unsigned more(unsigned x, unsigned n) { return x < n ? x : die(x) + 1; }
static unsigned gnu(unsigned x) { return x ?: die(x); }
static unsigned paren(unsigned x, unsigned n) { return x < n ? x : (die(x)); }
static unsigned nest(unsigned x, unsigned y, unsigned n)
{ return x < n ? y < n ? x + y : die(y + (x, 1)) : die(((x))); }
static unsigned args(unsigned x, unsigned n) { return x < n ? x * 2 : die(x < 3 ? x : n); }
static unsigned comma(unsigned x, unsigned n) { return (x < n ? (void)0 : (void)die(x), x + 10); }

#define TRY(name, call) do { \
        printf("%s\n", name); \
        if (!setjmp(env)) { call; } else printf("  left\n"); \
    } while (0)

uint32_t use32(const uint8_t *m, pc_size n, uint32_t at) { return get32(m, n, at) ^ get16(m, n, at + 1); }

int main(void)
{
    static const uint8_t m[8] = { 0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0 };
    unsigned i;

    for (i = 0; i < 9; i += 2)
        TRY("get16", printf("  %04x\n", get16(m, 8, i)));
    for (i = 0; i < 9; i += 3)
        TRY("get32", printf("  %08x\n", get32(m, 8, i)));
    for (i = 0; i < 4; i++)
        TRY("get48", printf("  %012llx\n", (unsigned long long)get48(m, 8, i)));
    for (i = 3; i < 7; i++)
        TRY("use32", printf("  %08x\n", use32(m, 7, i)));
    for (i = 4; i < 9; i++)
        TRY("pair", printf("  %u\n", pair(m, 8, i)));
    for (i = 0; i < 3; i++) {
        TRY("more", printf("  %u\n", more(i * 2, 3)));
        TRY("gnu", printf("  %u\n", gnu(i)));
        TRY("paren", printf("  %u\n", paren(i * 2, 3)));
        TRY("nest", printf("  %u\n", nest(i, 2 - i + i * i, 4)));
        TRY("args", printf("  %u\n", args(i + 1, 3)));
        TRY("comma", printf("  %u\n", comma(i * 3, 5)));
    }
    return 0;
}
