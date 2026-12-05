/* <stdio.h> for Personal C (PERSONALC.md 4.11): what safe code calls
 * without unsafe { }. printf and snprintf take a string literal as the
 * format, its conversions checked against the arguments; %s takes a
 * Slice<char>, a char array or a string (no NUL needed). Both write under
 * the stream's lock, so any thread may call them. */
#ifndef PC_STDIO_PH
#define PC_STDIO_PH

#include <stdio.h>

safe int printf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
/* at most len(buf) - 1 characters and a NUL; the length the whole would have */
safe int snprintf(borrow mut Slice<char> buf, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
safe int putchar(int c);
/* printf to stderr, stdout flushed first (Personal C's run time: a FILE *
 * is no value safe code holds) */
safe int pc_eprintf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
#define eprintf pc_eprintf
safe int puts(const char *s);

#endif
