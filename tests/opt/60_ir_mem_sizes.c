/* IR.20: memcpy and memset of a constant size from 1 to 128 bytes made
   inline: 8 bytes at a time, then 4, 2 and 1 (a struct of 12 bytes, 40, 100),
   at offsets that are not aligned, a byte not zero, the result the
   destination; 129 and 130 stay calls. Every size, every byte checked
   around the copy too (nothing written past it). The expected output is
   gcc's. */
#include <stdio.h>
#include <string.h>

static unsigned char src[300], dst[300];

static unsigned sum(void)
{
    unsigned h = 2166136261u;
    for (int i = 0; i < 300; i++)
        h = (h ^ dst[i]) * 16777619u;
    return h;
}

static void fill(void)
{
    for (int i = 0; i < 300; i++)
        src[i] = (unsigned char)(i * 7 + 3), dst[i] = (unsigned char)(255 - i);
}

#define CPY(n, o)                                                    \
    __attribute__((noinline)) static unsigned cpy_##n##_##o(void)   \
    {                                                                \
        fill();                                                      \
        void *r = memcpy(dst + o, src + 1 + o, n);                   \
        return sum() ^ (unsigned)((unsigned char *)r - dst);         \
    }
#define SET(n, o, c)                                                 \
    __attribute__((noinline)) static unsigned set_##n##_##o(void)   \
    {                                                                \
        fill();                                                      \
        void *r = memset(dst + o, c, n);                             \
        return sum() ^ (unsigned)((unsigned char *)r - dst);         \
    }
#define SIZES(X, o) X(1, o) X(2, o) X(3, o) X(5, o) X(7, o) X(9, o) X(12, o) X(15, o) X(16, o) X(23, o) \
    X(31, o) X(40, o) X(57, o) X(64, o) X(100, o) X(127, o) X(128, o) X(129, o) X(130, o)
#define CPYS(n, o) CPY(n, o)
#define SETS(n, o) SET(n, o, 0xa5)
SIZES(CPYS, 0)
SIZES(CPYS, 3)
SIZES(SETS, 0)
SIZES(SETS, 5)

/* a small struct cleared and filled, returned (style.h's web_len) */
struct len {
    float px, pct;
    unsigned kind;
};
__attribute__((noinline)) static struct len mklen(float px, int kind)
{
    struct len r;
    memset(&r, 0, sizeof r);
    r.px = px;
    r.kind = (unsigned)kind;
    return r;
}

int main(void)
{
    unsigned h = 0;
#define RUN_CPY(n, o) h = h * 31 + cpy_##n##_##o();
#define RUN_SET(n, o) h = h * 31 + set_##n##_##o();
    SIZES(RUN_CPY, 0)
    SIZES(RUN_CPY, 3)
    SIZES(RUN_SET, 0)
    SIZES(RUN_SET, 5)
    struct len l = mklen(2.5f, 3);
    printf("%08x %.1f %.1f %u\n", h, l.px, l.pct, l.kind);
    return 0;
}
