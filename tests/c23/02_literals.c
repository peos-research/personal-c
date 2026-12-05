/* C23 literals: u8'' (and u'' U''), u8"" (char8_t), u"" U"", adjacent
   literals with different prefixes, digit separators, binary constants */
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <uchar.h>

int main(void)
{
    const char *a = "abc" "def";
    unsigned short u16[] = u"héllo\U0001F600";
    unsigned int u32[] = U"hé" "llo";
    const unsigned short *p16 = u"x" "yz";
    printf("%s %zu %zu %d %d %d\n", a, sizeof u16 / 2, sizeof u32 / 4, u16[1], u16[5], u32[1]);
    printf("%d %d %d %u\n", p16[0], p16[2], (int)sizeof(u'x'), U'\U0001F600');
    printf("%d %d %zu\n", u8'a', _Generic(u8'a', unsigned char: 1, default: 0), sizeof(u8"é"));
    printf("%d %d %d\n", _Generic(u8"x", unsigned char *: 1, char *: 2, default: 0),
           _Generic(u"x", unsigned short *: 1, default: 0),
           _Generic(U"x", unsigned int *: 1, default: 0));
    printf("%d %d\n", _Generic(u8'a', char8_t: 1, default: 0),
           _Generic(u'a', char16_t: 1, default: 0));
    const wchar_t *w = L"ab" "c";
    printf("%d %d %zu\n", w[0], w[2], sizeof(L"ab" "c") / sizeof(wchar_t));
    unsigned short m[] = "é" u"x";
    printf("%zu %d %d\n", sizeof m / 2, m[0], m[1]);
    /* an unprefixed literal joined to a wide one is read as wide */
    printf("%d %zu\n", (int)("\343\201\202" L"")[0], sizeof("\343\201\202" L"") / sizeof(wchar_t));
    char s[] = "a" "b" "c";
    printf("%s %zu\n", s, sizeof s);
    printf("%d %d %d %ld\n", 1'000'000, 0x1'F, 0b1'0, 0'7'7L);
    printf("%g %g\n", 1'0.2'5e1'0, 0x1'0p1);
    printf("%d %d\n", 0b101, 0B11'11);
    return 0;
}
