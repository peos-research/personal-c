/* Library calls that write nothing the caller sees (IR.21, ir_call_nowrite):
   what was known of memory before strlen, memcmp, memchr ... is known after
   them, and a loop with only such calls keeps a load out of it; but a
   store before one is read by it (never dropped as written over), and a
   call of any other function (one that writes, a static of such a name
   would not be the library's) ends what is known. The expected output is
   gcc's. */
#include <stdio.h>
#include <string.h>

static char g[32];

__attribute__((noinline)) static void poke(char *p)
{
    p[1] = 'z';
}

__attribute__((noinline)) static long stores_read(char *b)
{
    long r = 0;
    b[0] = 'a';
    b[1] = 0;
    r += strlen(b);        /* (reads the stores: 1) */
    b[1] = 'b';
    b[2] = 0;
    r = r * 10 + strlen(b); /* 2 */
    b[0] = 'x';
    r = r * 10 + (memcmp(b, "xb", 2) == 0);
    b[0] = 'y';             /* (the last store wins) */
    return r * 100 + b[0];
}

__attribute__((noinline)) static long across(const char *s, char *w)
{
    long r = 0;
    char c = s[0];
    r += strlen(s);
    r += s[0] == c;         /* (known across strlen) */
    poke(w);                /* (writes: nothing known after) */
    r = r * 10 + w[1];
    r += memchr(s, s[1], 8) != NULL;
    return r;
}

__attribute__((noinline)) static int loop(const char *v, const char *c, int n)
{
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (memchr(v + i, c[0], 4))
            k += c[0];      /* (c[0] the same each round) */
        if (!strncmp(v + i, c, 2))
            k ^= i;
    }
    return k;
}

int main(void)
{
    char b[8] = { 0 }, w[8] = "abcdefg";
    long h = stores_read(b);
    strcpy(g, "hello world, hello");
    h = h * 31 + across(g, w);
    h = h * 31 + loop(g, "lo", 12);
    h = h * 31 + loop(g, "he", 14);
    printf("%ld %s %s\n", h, b, w);
    return 0;
}
