/* __has_attribute: 1 for the GNU attributes pecc keeps the meaning of,
   both spellings (x and __x__) and as gnu::x, also in __has_c_attribute;
   0 for the ones it reads and does nothing with (format, const, pure,
   nodebug, cdecl, stdcall, dllexport, dllimport, nodecorate: gcc answers
   1 for most, so this output is pecc's, not gcc's), for names it does not
   know and for other prefixes; the name not macro-expanded (gcc expands
   it); #ifdef, defined and #elifdef see it. Then every attribute of
   pecc's table used, the kept ones' effect checked. */
#include <stdio.h>
#include <string.h>
#include <stddef.h>

/* as Brotli asks: the operator in a macro's expansion */
#define HAS(a) __has_attribute(a)
#define KEPT(a, b) (__has_attribute(a) && __has_attribute(b))
#if KEPT(section, __section__) && KEPT(aligned, __aligned__) && KEPT(packed, __packed__) \
    && KEPT(weak, __weak__) && KEPT(alias, __alias__) && KEPT(visibility, __visibility__) \
    && KEPT(cleanup, __cleanup__) && KEPT(constructor, __constructor__) \
    && KEPT(destructor, __destructor__)
#define K1 1
#else
#define K1 0
#endif
#if KEPT(always_inline, __always_inline__) && KEPT(noinline, __noinline__) \
    && KEPT(noclone, __noclone__) && KEPT(noipa, __noipa__) && KEPT(used, __used__) \
    && KEPT(unused, __unused__) && KEPT(fallthrough, __fallthrough__) \
    && KEPT(noreturn, __noreturn__) && KEPT(returns_twice, __returns_twice__)
#define K2 1
#else
#define K2 0
#endif
#if KEPT(no_stack_protector, __no_stack_protector__) && KEPT(stack_protect, __stack_protect__) \
    && KEPT(mode, __mode__) && KEPT(vector_size, __vector_size__) \
    && KEPT(may_alias, __may_alias__) && KEPT(target, __target__) \
    && KEPT(target_clones, __target_clones__)
#define K3 1
#else
#define K3 0
#endif
#if HAS(always_inline) && HAS(noinline) && HAS(aligned) && HAS(unused)
#define MACRO 1
#else
#define MACRO 0
#endif
/* a macro of an attribute's name: not expanded */
#define packed nothing_here
#define my_attr aligned
#if __has_attribute(packed) && !__has_attribute(my_attr) && !__has_attribute(nothing_here)
#define NOEXP 1
#else
#define NOEXP 0
#endif
#undef packed
#if __has_attribute(gnu::aligned) && __has_attribute(__gnu__::__noinline__) \
    && __has_c_attribute(gnu::always_inline) && __has_c_attribute(__gnu__::fallthrough)
#define GNU 1
#else
#define GNU 0
#endif
#if __has_attribute(clang::aligned) || __has_attribute(gnu::format) \
    || __has_c_attribute(gnu::format) || __has_c_attribute(gnu::no_such_attribute)
#define PREFIX 1
#else
#define PREFIX 0
#endif
#if __has_c_attribute(fallthrough) == 201910 && __has_c_attribute(noreturn) == 202202
#define CATTR 1
#else
#define CATTR 0
#endif
#if __has_attribute(format) || __has_attribute(__format__)
#define FORMAT 1
#else
#define FORMAT 0
#endif
#if __has_attribute(const) || __has_attribute(__const__) || __has_attribute(__const) \
    || __has_attribute(pure) || __has_attribute(__pure__)
#define CONSTPURE 1
#else
#define CONSTPURE 0
#endif
#if __has_attribute(nodebug) || __has_attribute(__nodebug__)
#define NODEBUG 1
#else
#define NODEBUG 0
#endif
#if __has_attribute(cdecl) || __has_attribute(__cdecl__) || __has_attribute(__cdecl) \
    || __has_attribute(stdcall) || __has_attribute(__stdcall__) || __has_attribute(__stdcall)
#define CALLCONV 1
#else
#define CALLCONV 0
#endif
#if __has_attribute(dllexport) || __has_attribute(dllimport) || __has_attribute(nodecorate)
#define PE 1
#else
#define PE 0
#endif
#if __has_attribute(cold) || __has_attribute(hot) || __has_attribute(malloc) \
    || __has_attribute(nonstring) || __has_attribute(no_sanitize) || __has_attribute(model) \
    || __has_attribute(deprecated) || __has_attribute(nonnull) \
    || __has_attribute(warn_unused_result) || __has_attribute(fastcall) \
    || __has_attribute(regparm) || __has_attribute(no_such_attribute)
#define UNKNOWN 1
#else
#define UNKNOWN 0
#endif

int ctor_ran, cleanups;
__attribute__((constructor)) static void ctor(void) { ctor_ran = 1; }
__attribute__((__destructor__)) static void dtor(void) { }
static void clean(int *p) { cleanups += *p; }
int weak_fn(void) __attribute__((weak));
int aliased(void) { return 42; }
int alias_of(void) __attribute__((alias("aliased")));
__attribute__((visibility("hidden"))) int hidden_var = 5;
__attribute__((section(".data.pecc90"))) int in_section = 6;
__attribute__((__aligned__(64))) static char al64[3];
struct __attribute__((__packed__)) pk { char c; int i; };
typedef int qi __attribute__((mode(QI)));
typedef int di __attribute__((__mode__(__DI__)));
typedef int v4 __attribute__((vector_size(16)));
typedef unsigned short __attribute__((may_alias)) alias16;
static inline __attribute__((always_inline)) int ai(int x) { return x * 3; }
__attribute__((noinline, noclone)) int ni(int x) { return x + 1; }
__attribute__((__noipa__)) int nipa(int x) { return x + 2; }
/* emitted though nothing calls it */
static inline __attribute__((used)) int used_fn(void) { return 7; }
__attribute__((unused)) static int unused_var;
__attribute__((noreturn)) void die(void);
int my_setjmp(void) __attribute__((returns_twice));
__attribute__((no_stack_protector)) int nossp(int x) { return x - 1; }
__attribute__((stack_protect)) int ssp(int x) { char b[8]; memset(b, x, sizeof b); return b[3]; }
__attribute__((target("avx2"))) int avx2_fn(int x) { return x ^ 1; }
__attribute__((target_clones("avx2", "default"))) int tc(int x) { return x * 2; }
/* read, not kept */
__attribute__((format(printf, 1, 2))) int fmt(const char *f, ...);
__attribute__((const)) int cf(int x) { return x; }
__attribute__((__const__, pure)) int pf(int x) { return x; }
struct __attribute__((nodebug)) nd { int a; };
__attribute__((cdecl)) int cd(int x) { return x; }
__attribute__((stdcall)) int sc(int x) { return x; }
__attribute__((dllexport)) int de(int x) { return x; }
__attribute__((dllimport)) int dimp(int x);
__attribute__((nodecorate)) int dn(int x) { return x; }

static int fall(int x)
{
    int r = 0;
    switch (x) {
    case 1:
        r++;
        __attribute__((fallthrough));
    case 2:
        r += 2;
        ; __attribute__((__fallthrough__));
    default:
        r += 4;
    }
    return r;
}

int main(void)
{
    int n = 0;
#ifdef __has_attribute
    n |= 1;
#endif
#if defined(__has_attribute) && defined __has_attribute
    n |= 2;
#endif
#if 0
#elifdef __has_attribute
    n |= 4;
#endif
#ifndef __has_attribute
    n |= 8;
#endif
    printf("defined %d\n", n);
    printf("kept %d %d %d\n", K1, K2, K3);
    printf("macro %d not-expanded %d\n", MACRO, NOEXP);
    printf("gnu %d other-prefix %d c-attribute %d\n", GNU, PREFIX, CATTR);
    printf("format %d const-pure %d nodebug %d\n", FORMAT, CONSTPURE, NODEBUG);
    printf("cdecl-stdcall %d pe %d unknown %d\n", CALLCONV, PE, UNKNOWN);

    printf("ctor %d\n", ctor_ran);
    {
        int a __attribute__((cleanup(clean))) = 3;
        int b __attribute__((__cleanup__(clean))) = 4;
        (void)a, (void)b;
    }
    printf("cleanups %d\n", cleanups);
    printf("weak %d\n", weak_fn == NULL);
    printf("alias %d\n", alias_of());
    printf("hidden %d section %d\n", hidden_var, in_section);
    printf("aligned %d\n", (int)((size_t)al64 % 64));
    printf("packed %d %d\n", (int)sizeof(struct pk), (int)offsetof(struct pk, i));
    printf("mode %d %d\n", (int)sizeof(qi), (int)sizeof(di));
    printf("vector %d\n", (int)sizeof(v4));
    {
        unsigned int w = 0x12345678;
        alias16 *p = (alias16 *)&w;
        printf("may_alias %x\n", p[0] + p[1]);
    }
    printf("inline %d %d %d\n", ai(5), ni(5), nipa(5));
    printf("ssp %d %d\n", nossp(5), ssp(2));
    printf("clones %d\n", tc(21));
    printf("fall %d %d %d\n", fall(1), fall(2), fall(3));
    printf("read %d %d %d %d %d\n", cf(1), pf(2), cd(3), sc(4), de(5) + dn(0));
    return 0;
}
