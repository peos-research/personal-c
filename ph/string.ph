/* <string.h> for Personal C (PERSONALC.md 4.11): its C strings are
 * string literals or characters with a NUL among them (checked when the
 * call is made). Comparing and searching slices: compare() and find(),
 * the language's own (4.4). strlen is left out: gcc's string.h makes it a
 * built-in. */
#ifndef PC_STRING_PH
#define PC_STRING_PH

#include <string.h>

safe int strcmp(const char *a, const char *b);
safe int strncmp(const char *a, const char *b, size_t n);

#endif
