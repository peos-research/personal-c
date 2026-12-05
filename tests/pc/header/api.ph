/* A Personal C header (PERSONALC.md 3): included by impl.pc as it is, and
 * by C code as the api.h that pecc --header makes of it. */
#ifndef API_PH
#define API_PH

#include <stddef.h>

struct stats {
    int min, max;
    long total;
};

/* a function pointer returning a type from an included header */
struct hooks {
    size_t (*hash)(const char *s);
};

int sum(borrow Slice<int> v);
void fill(borrow mut Slice<int> v, int first);
size_t count(borrow Slice<const char> s, char c);
struct stats measure(borrow Slice<int> v, borrow mut struct stats *out);

#endif
