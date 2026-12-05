/* IR.18: a static function called once is copied into its caller whatever
   its size (the front counts its uses so far, the file's text says none
   follow). Each of these must still give gcc's answers: one called once
   (large, with a loop and a frame), one called from two places (stays a
   call), one whose address is taken too, a recursive one, and one called
   through a macro defined before it, the rule's known miss (copied in at
   its first call, called at the others). The expected output is gcc's. */
#include <stdio.h>
#include <string.h>

#define VIA_MACRO(x) twice_by_macro(x)

static unsigned twice_by_macro(unsigned x);

static unsigned once_big(const char *s, unsigned seed)
{
    unsigned h = seed, n = 0;
    char buf[32];
    size_t l = strlen(s);
    if (l > sizeof buf - 1)
        l = sizeof buf - 1;
    memcpy(buf, s, l);
    buf[l] = 0;
    for (size_t i = 0; i < l; i++) {
        unsigned char c = (unsigned char)buf[i];
        if (c == ' ' || c == '\t' || c == '\n')
            n++;
        else if (c >= 'a' && c <= 'z')
            h = h * 31 + (c - 'a');
        else if (c >= 'A' && c <= 'Z')
            h = h * 37 + (c - 'A') * 3;
        else
            h ^= c << (i & 7);
        if ((h & 0xff) == 0x5a)
            h += n * 7;
    }
    return h ^ (n << 24);
}

static unsigned twice(unsigned x)
{
    unsigned r = 0;
    for (unsigned i = 0; i < x % 13; i++)
        r += i * x;
    return r;
}

static unsigned pointed(unsigned x)
{
    return x * 2654435761u + 7;
}

static unsigned rec(unsigned x)
{
    return x < 2 ? x : rec(x - 1) + rec(x - 2);
}

static unsigned twice_by_macro(unsigned x)
{
    unsigned r = x;
    for (int i = 0; i < 5; i++)
        r = r * 3 + (unsigned)i;
    return r;
}

__attribute__((noinline)) static unsigned run(const char *s)
{
    unsigned (*fp)(unsigned) = pointed;
    unsigned a = once_big(s, 17);
    unsigned b = twice(a) + twice(a + 1);
    unsigned c = pointed(b) + fp(a);
    unsigned d = rec(12);
    unsigned e = VIA_MACRO(a) + VIA_MACRO(b);
    return a ^ b ^ c ^ d ^ e;
}

int main(void)
{
    printf("%08x\n", run("Hello wide World, 42 times"));
    printf("%08x\n", run("tabs\tand\nnewlines"));
    return 0;
}
