/* C23 preprocessor: #elifdef, #elifndef, __VA_OPT__ (with ## and #),
   __has_c_attribute, __has_include, #warning */
#include <stdio.h>

#define F(a, ...) f(a __VA_OPT__(,) __VA_ARGS__)
#define G(X, ...) X __VA_OPT__(- X ## __VA_ARGS__) end
#define S(...) #__VA_OPT__(x __VA_ARGS__ y)
#define H(a, ...) a ## __VA_OPT__(b) ## c
#define EMPTY
#define C(...) [__VA_OPT__(<__VA_ARGS__>)]
#define STR_(...) #__VA_ARGS__
#define STR(...) STR_(__VA_ARGS__)
#define STR_STUFF(X,...) #__VA_OPT__(X X ## X __VA_ARGS__ X ## ## X X)
#define M(x,y,z) x ## ## y ## ## z
#define M2(X, ...) __VA_OPT__(a X) ## b
#define M3(X, ...) a ## __VA_OPT__(X b)
#define M4(X, ...) __VA_OPT__(a X ## X) ## b
#define PASTE_IN(A,B,...) #__VA_OPT__(A##B)

static int f(int a, ...) { return a; }

#if 0
#elifdef F
static const char *e1 = "elifdef";
#else
#error elifdef
#endif
#ifdef NOPE
#error ifdef
#elifndef NOPE
static const char *e2 = "elifndef";
#endif
#if 0
#elifdef NOPE
#error elifdef NOPE
#elifndef F
#error elifndef F
#else
static const char *e3 = "else";
#endif

#if !defined __has_c_attribute
#error __has_c_attribute
#endif
#if __has_c_attribute(nodiscard) >= 202003L && __has_c_attribute(fallthrough) \
    && __has_c_attribute(maybe_unused) && __has_c_attribute(deprecated) \
    && __has_c_attribute(noreturn) && __has_c_attribute(__nodiscard__) \
    && !__has_c_attribute(bogus) && __has_c_attribute(gnu::packed) \
    && !__has_c_attribute(vendor::thing)
static const char *e4 = "__has_c_attribute";
#endif
#if __has_include(<stdio.h>) && !__has_include("no such header.h")
static const char *e5 = "__has_include";
#endif

#warning this warning is expected

int main(void)
{
    printf("%d %d %d\n", F(1), F(2, 3, 4), F(5,));
    printf("%s|%s\n", STR(G(a)), STR(G(a, b)));
    printf("%s|%s\n", S(), S(1));
    printf("%s|%s\n", STR(H(x)), STR(H(x, 1)));
    printf("%s|%s|%s\n", STR(C()), STR(C(EMPTY)), STR(C(1, 2)));
    printf("<%s> <%s>\n", STR_STUFF(,M(,,3)), STR_STUFF(,3));
    printf("<%s> <%s> <%s>\n", STR(M2(,.)), STR(M3(,.)), STR(M4(,.)));
    printf("<%s>\n", PASTE_IN(X, Y, z));
    printf("%s %s %s %s %s\n", e1, e2, e3, e4, e5);
    return 0;
}
