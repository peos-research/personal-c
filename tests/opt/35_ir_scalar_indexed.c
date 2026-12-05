/* -fopt-irinline: a local char whose address a function inlined indexes
   (ucd_put_bytes(&o, &d, 1): p[i], an array of one) stays memory: its
   store was made a value while the indexed load read the frame (libc's
   punycode encoder wrote nothing) */
#include <stdio.h>
#include <stdint.h>
#include <stddef.h>
struct ucd_out { char *dst; size_t cap, n; };
static inline void ucd_put_bytes(struct ucd_out *o, const char *p, size_t k)
{
    for (size_t i = 0; i < k; i++, o->n++)
        if (o->n < o->cap)
            o->dst[o->n] = p[i];
}
static char digit(uint32_t d) { return (char)(d < 26 ? 'a' + d : '0' + d - 26); }

size_t __attribute__((noinline)) enc(const uint32_t *in, size_t len, char *dst, size_t cap)
{
    struct ucd_out o = { dst, cap, 0 };
    for (size_t i = 0; i < len; i++) {
        if (in[i] < 0x80) {
            char b = (char)in[i];
            ucd_put_bytes(&o, &b, 1);
        }
    }
    ucd_put_bytes(&o, "-", 1);
    for (size_t i = 0; i < len; i++) {
        uint32_t q = in[i];
        while (q >= 36) {
            char d = digit(q % 36);
            ucd_put_bytes(&o, &d, 1);
            q /= 36;
        }
        char d = digit(q);
        ucd_put_bytes(&o, &d, 1);
    }
    return o.n;
}

int main(void)
{
    uint32_t in[] = { 'f', 'a', 0xdf, 1000, 77, 0x10000 };
    char buf[64] = { 0 };
    size_t n = enc(in, 6, buf, sizeof buf - 1);
    printf("%zu %s\n", n, buf);
    return 0;
}
