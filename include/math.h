/* pecc's <math.h>: the C library's, with isnan, isinf and isfinite as
   pecc's builtins, comparisons of the value with itself (PECC.md 13), where
   a library keeps its own builtins for gcc and clang and calls a function
   for any other compiler (glibc's __isnan) */
#include_next <math.h>

#undef isnan
#define isnan(x) __builtin_isnan(x)
#undef isinf
#define isinf(x) __builtin_isinf(x)
#undef isfinite
#define isfinite(x) __builtin_isfinite(x)
