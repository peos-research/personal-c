/* C23 #embed: limit, prefix, suffix, if_empty; __has_embed */
#include <stdio.h>
#define LIM 3
static const unsigned char all[] = {
#embed "04_embed.bin"
};
static const unsigned char part[] = {
#embed "04_embed.bin" limit(LIM + 1)
};
static const int fix[] = {
#embed "04_embed.bin" limit(2) prefix(100, ) suffix(, 200)
};
static const int e[] = {
#embed "04_embed_empty.bin" prefix(1,) suffix(,2) if_empty(-1)
};
static const int lim0[] = {
#embed "04_embed.bin" limit(0) if_empty(42)
};
#if __has_embed("04_embed.bin") == __STDC_EMBED_FOUND__ \
    && __has_embed("04_embed_empty.bin") == __STDC_EMBED_EMPTY__ \
    && __has_embed("04_no_such_file.bin") == __STDC_EMBED_NOT_FOUND__ \
    && __has_embed("04_embed.bin" limit(0)) == __STDC_EMBED_EMPTY__ \
    && __has_embed(<04_embed.bin>) == __STDC_EMBED_NOT_FOUND__ \
    && !__has_embed("04_embed.bin" vendor::thing)
static const char *h = "__has_embed";
#else
static const char *h = "__has_embed wrong";
#endif

int main(void)
{
    int seven =
#embed "04_embed_seven.txt"
    ;
    printf("%zu %c%c %zu %d\n", sizeof all, all[0], all[9], sizeof part, part[3]);
    printf("%zu %d %d %d %d\n", sizeof fix / sizeof *fix, fix[0], fix[1], fix[2], fix[3]);
    printf("%zu %d %zu %d\n", sizeof e / sizeof *e, e[0], sizeof lim0 / sizeof *lim0, lim0[0]);
    printf("%s %d\n", h, seven);
    return 0;
}
