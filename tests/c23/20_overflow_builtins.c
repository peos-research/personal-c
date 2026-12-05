/* GCC's integer overflow builtins: __builtin_add_overflow, _sub_, _mul_
   over operands and results of mixed sizes and signedness (bool operands
   too), each at boundary values (each converted, wrapping, to the
   operand's type); the stored results and the flags hashed per (a, b, r)
   types; the _p forms must agree with the flag. Then the typed forms
   (sadd, uaddl, smulll, ...), operands evaluated once and in order, a
   constant _p in a static assertion, a call through a pointer result,
   the flag in conditions. The expected output is gcc's. */
#include <limits.h>
#include <stdio.h>

static const unsigned long long vals[] = {
    0, 1, 2, 3, 7, 100, 127, 128, 129, 255, 256, 32767, 32768, 32769, 46340, 46341, 65535, 65536,
    2147483647, 2147483648ull, 2147483649ull, 3037000499ull, 3037000500ull, 4294967295ull, 4294967296ull,
    0x7ffffffffffffffeull, 0x7fffffffffffffffull, 0x8000000000000000ull, 0x8000000000000001ull,
    (unsigned long long)-1, (unsigned long long)-2, (unsigned long long)-3, (unsigned long long)-100,
    (unsigned long long)-127, (unsigned long long)-128, (unsigned long long)-129, (unsigned long long)-32768,
    (unsigned long long)-32769, (unsigned long long)-46341, (unsigned long long)-2147483647ll - 1,
    (unsigned long long)-2147483647ll - 2, (unsigned long long)-3037000500ll, (unsigned long long)-4294967296ll,
    0x123456789abcdefull, 0xfedcba9876543210ull,
};
#define NV (sizeof vals / sizeof vals[0])

static unsigned long long hash;
static int mismatches;

static void mix(int flag, unsigned long long r)
{
    hash = (hash ^ (unsigned long long)flag) * 0x100000001b3ull;
    hash = (hash ^ r) * 0x100000001b3ull;
}

#define FN(na, ta, nb, tb, nr, tr)                                                  \
    static void t_##na##_##nb##_##nr(void)                                          \
    {                                                                               \
        unsigned i, j;                                                              \
        hash = 0xcbf29ce484222325ull;                                               \
        for (i = 0; i < NV; i++)                                                    \
            for (j = 0; j < NV; j++) {                                              \
                ta a = (ta)vals[i];                                                 \
                tb b = (tb)vals[j];                                                 \
                tr r = 0;                                                           \
                int o;                                                              \
                o = __builtin_add_overflow(a, b, &r);                               \
                mix(o, (unsigned long long)r);                                      \
                if (o != __builtin_add_overflow_p(a, b, (tr)0))                     \
                    mismatches++;                                                   \
                o = __builtin_sub_overflow(a, b, &r);                               \
                mix(o, (unsigned long long)r);                                      \
                if (o != __builtin_sub_overflow_p(a, b, (tr)0))                     \
                    mismatches++;                                                   \
                o = __builtin_mul_overflow(a, b, &r);                               \
                mix(o, (unsigned long long)r);                                      \
                if (o != __builtin_mul_overflow_p(a, b, (tr)0))                     \
                    mismatches++;                                                   \
            }                                                                       \
        printf("%s %s %s %016llx\n", #ta, #tb, #tr, hash);                          \
    }

#define FR(na, ta, nb, tb)                                                          \
    FN(na, ta, nb, tb, sc, signed char) FN(na, ta, nb, tb, uc, unsigned char)        \
    FN(na, ta, nb, tb, ss, short) FN(na, ta, nb, tb, si, int)                        \
    FN(na, ta, nb, tb, ui, unsigned) FN(na, ta, nb, tb, sl, long)                    \
    FN(na, ta, nb, tb, ul, unsigned long) FN(na, ta, nb, tb, ull, unsigned long long)
#define FB(na, ta)                                                                  \
    FR(na, ta, sc, signed char) FR(na, ta, uc, unsigned char) FR(na, ta, us, unsigned short) \
    FR(na, ta, si, int) FR(na, ta, ui, unsigned) FR(na, ta, sl, long)                \
    FR(na, ta, ul, unsigned long) FR(na, ta, b, _Bool)
FB(sc, signed char)
FB(uc, unsigned char)
FB(us, unsigned short)
FB(si, int)
FB(ui, unsigned)
FB(sl, long)
FB(ul, unsigned long)
FB(b, _Bool)

#define CN(na, nb, nr) t_##na##_##nb##_##nr();
#define CR(na, nb) CN(na, nb, sc) CN(na, nb, uc) CN(na, nb, ss) CN(na, nb, si) CN(na, nb, ui) \
    CN(na, nb, sl) CN(na, nb, ul) CN(na, nb, ull)
#define CB(na) CR(na, sc) CR(na, uc) CR(na, us) CR(na, si) CR(na, ui) CR(na, sl) CR(na, ul) CR(na, b)

static int calls, ncalls;
static int next(int v) { calls |= 1 << v; ncalls++; return v; }

static long *where(long *p) { calls |= 1 << 9; ncalls++; return p; }

static int sat_add(int a, int b)
{
    int r;
    if (__builtin_sadd_overflow(a, b, &r))
        return a < 0 ? INT_MIN : INT_MAX;
    return r;
}

_Static_assert(__builtin_add_overflow_p(INT_MAX, 1, (int)0), "a constant");
_Static_assert(!__builtin_mul_overflow_p(65535, 65537, (unsigned)0), "a constant");

int main(void)
{
    int i, r;
    unsigned u;
    long l, ls[2] = { 0, 0 };
    unsigned long ul;
    long long ll;
    unsigned long long ull;
    short s;

    CB(sc) CB(uc) CB(us) CB(si) CB(ui) CB(sl) CB(ul) CB(b)
    printf("mismatches %d\n", mismatches);

    printf("sadd %d", __builtin_sadd_overflow(INT_MAX, 1, &r)); printf(" %d\n", r);
    printf("saddl %d", __builtin_saddl_overflow(LONG_MIN, -1, &l)); printf(" %ld\n", l);
    printf("saddll %d", __builtin_saddll_overflow(5, 6, &ll)); printf(" %lld\n", ll);
    printf("uadd %d", __builtin_uadd_overflow(UINT_MAX, 2, &u)); printf(" %u\n", u);
    printf("uaddl %d", __builtin_uaddl_overflow(ULONG_MAX, 0, &ul)); printf(" %lu\n", ul);
    printf("uaddll %d", __builtin_uaddll_overflow(ULLONG_MAX, 1, &ull)); printf(" %llu\n", ull);
    printf("ssub %d", __builtin_ssub_overflow(INT_MIN, 1, &r)); printf(" %d\n", r);
    printf("ssubl %d", __builtin_ssubl_overflow(0, LONG_MIN, &l)); printf(" %ld\n", l);
    printf("ssubll %d", __builtin_ssubll_overflow(-5, 6, &ll)); printf(" %lld\n", ll);
    printf("usub %d", __builtin_usub_overflow(1, 2, &u)); printf(" %u\n", u);
    printf("usubl %d", __builtin_usubl_overflow(7, 7, &ul)); printf(" %lu\n", ul);
    printf("usubll %d", __builtin_usubll_overflow(0, 1, &ull)); printf(" %llu\n", ull);
    printf("smul %d", __builtin_smul_overflow(46341, 46341, &r)); printf(" %d\n", r);
    printf("smull %d", __builtin_smull_overflow(LONG_MIN, -1, &l)); printf(" %ld\n", l);
    printf("smulll %d", __builtin_smulll_overflow(-3037000499ll, 3037000499ll, &ll)); printf(" %lld\n", ll);
    printf("umul %d", __builtin_umul_overflow(65536, 65536, &u)); printf(" %u\n", u);
    printf("umull %d", __builtin_umull_overflow(ULONG_MAX, 1, &ul)); printf(" %lu\n", ul);
    printf("umulll %d", __builtin_umulll_overflow(1ull << 32, 1ull << 32, &ull)); printf(" %llu\n", ull);
    /* the typed forms convert their operands as a call does */
    printf("sadd conv %d", __builtin_sadd_overflow(4294967295u, 0, &r)); printf(" %d\n", r);

    /* each operand once */
    i = __builtin_add_overflow(next(1), next(2), where(&ls[1]));
    printf("once %d %ld %x %d\n", i, ls[1], calls, ncalls);
    i = 4, u = 5;
    r = __builtin_mul_overflow(i++, u++ + 3, &l);
    printf("incs %d %d %u %ld\n", r, i, u, l);

    /* a char result, a short one, in conditions */
    if (__builtin_add_overflow(200, 100, &s) || s != 300)
        printf("short wrong\n");
    {
        char c;
        signed char sc;
        printf("char %d", __builtin_add_overflow(100, 27, &c)); printf(" %d\n", c);
        printf("char %d", __builtin_add_overflow(100, 28, &sc)); printf(" %d\n", sc);
    }
    for (i = 0, r = 1; !__builtin_mul_overflow(r, 3, &r); i++)
        ;
    printf("powers of 3 in an int: %d (%d)\n", i, r);
    printf("sat %d %d %d\n", sat_add(INT_MAX - 1, 5), sat_add(INT_MIN + 1, -5), sat_add(-4, 9));
    return 0;
}
