/* <stdlib.h> for Personal C (PERSONALC.md 4.11). Memory is alloc() and
 * release() (4.2), not malloc and free; exit() is left out: two threads
 * calling it at once is undefined in C (return from main).
 */
#ifndef PC_STDLIB_PH
#define PC_STDLIB_PH

#include <stdlib.h>

safe void abort(void);
/* a C string's number (the int or long strtol gives, its value cut to fit) */
safe int atoi(const char *s);
safe long atol(const char *s);

#endif
