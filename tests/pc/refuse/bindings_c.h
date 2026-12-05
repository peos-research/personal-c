/* C's declarations, as a C library's header has them */
#include <stddef.h>
#include <stdint.h>

int put_bytes(int fd, const void *bytes, uint32_t n);
int put_words(const uint16_t *w, size_t n);
int put_signed(const char *s, int n);
int put_one(const char *s);
long count(int x);
int with_rest(int x, ...);
