/* Characters and tokens: UTF-8 of every length in every kind of string and
   character, identifiers of other alphabets, the smallest and largest
   character of each length, white space, spliced lines, literals through #
   and ##, __DATE__ and __TIME__, #pragma pack's stack, floats of base 16,
   enums' types, attributes on statements. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int bad;
#define CHECK(x) do { if (!(x)) bad++, printf("line %d: %s\n", __LINE__, #x); } while (0)
#define STR(x) #x
#define XSTR(x) STR(x)
#define GLUE(a, b) a##b

static void strings(void)
{
    static const __CHAR32_TYPE__ u32[] = U"aé€😀\u0101\U0010ffff";
    static const __CHAR16_TYPE__ u16[] = u"aé€😀";
    static const __WCHAR_TYPE__ wide[] = L"é€";
    static const unsigned char u8s[] = u8"é€😀";
    CHECK(sizeof u32 == 28 && u32[0] == 'a' && u32[1] == 0xe9 && u32[2] == 0x20ac && u32[3] == 0x1f600);
    CHECK(u32[4] == 0x101 && u32[5] == 0x10ffff && u32[6] == 0);
    CHECK(sizeof u16 == 12 && u16[2] == 0x20ac && u16[3] == 0xd83d && u16[4] == 0xde00 && u16[5] == 0);
    CHECK(sizeof wide / sizeof *wide == 3 && wide[0] == 0xe9 && wide[1] == 0x20ac);
    CHECK(sizeof u8s == 10 && !memcmp(u8s, "\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80", 10));
    /* the first and last character of three and four bytes, and those about
       the surrogates */
    CHECK(U'ࠀ' == 0x800 && U'퟿' == 0xd7ff && U'豈' == 0x8c48 && U'𐀀' == 0x10000 && U'􏿿' == 0x10ffff);
    CHECK(U'é' == 0xe9 && u'€' == 0x20ac && L'€' == 0x20ac && u8'a' == 'a');
    CHECK("\e"[0] == 27 && "\?\'\"\\"[3] == '\\' && '\377' == (char)255 && '\x7f' == 127);
    /* kinds joined */
    CHECK(sizeof(U"a" "b") == 12 && sizeof(u"a" u"b") == 6);
}

static void identifiers(void)
{
    int größe = 3, āb = 4, a$b = 5;
    CHECK(größe + āb + a$b == 12);
}

static void tokens(void)
{
    /* white space and spliced lines */
    int a = 1 + + 1, spl\
iced = 4;
    CHECK(a == 2 && spliced == 4);
    CHECK(!strcmp(STR('\n' "a\"b" L"w" u8"x" 1.5e+3f 0x10), "'\\n' \"a\\\"b\" L\"w\" u8\"x\" 1.5e+3f 0x10"));
    CHECK(!strcmp(XSTR(GLUE(1, 2) GLUE(<, <=) GLUE(x, ) GLUE(, y) ...), "12 <<= x y ..."));
    CHECK(!strcmp(STR(  a   +
        b  ), "a + b"));
    CHECK(GLUE(0x, 1F) == 31 && GLUE(1, .5) == 1.5);
    CHECK(0x1.8p+1 == 3.0 && 0x.8p0f == 0.5f && 0b101 == 5 && 1'000'000 == 1000000 && 0x1p-1074 > 0);
    CHECK(0x1.921fb54442d18p1 == 3.141592653589793 && 1e400L > 1e308 && .5 == 5e-1);
    CHECK(100wb == 100 && 7uwb == 7u && _Generic(3wb, _BitInt(3): 1, default: 0));
    CHECK(true && !false && _Generic(true, bool: 1, default: 0));
}

static void date(void)
{
    static const char months[] = "JanFebMarAprMayJunJulAugSepOctNovDec";
    char month[4] = { 0 };
    int day = 0, year = 0, h, m, s;
    CHECK(sizeof __DATE__ == 12 && sizeof __TIME__ == 9);
    CHECK(sscanf(__DATE__, "%3s %d %d", month, &day, &year) == 3);
    CHECK(strstr(months, month) && day >= 1 && day <= 31 && year >= 2025);
    CHECK(sscanf(__TIME__, "%d:%d:%d", &h, &m, &s) == 3 && h >= 0 && h < 24 && m < 60 && s <= 60);
}

#pragma pack(push, 1)
struct tight { char c; int i; };
#pragma pack(push)
#pragma pack(2)
struct half { char c; int i; };
#pragma pack()
struct loose { char c; int i; };
#pragma pack(pop)
struct tight2 { char c; long i; };
#pragma pack(pop)
struct loose2 { char c; long i; };

static void packs(void)
{
    CHECK(sizeof(struct tight) == 5 && sizeof(struct half) == 6 && sizeof(struct loose) == 8);
    CHECK(sizeof(struct tight2) == 9 && sizeof(struct loose2) == 16);
}

enum small : unsigned char { S_A = 250, S_B };
enum wide : long { W_A = 1l << 40 };
enum by_unsigned : unsigned { U_A = 0xffffffffu };
enum by_short : short { H_A = -1 };
enum by_int : int { I_A = 1 };
enum by_signed : signed char { G_A = -128 };
enum by_const : const int { C_A = 1 };
enum by_bool : bool { B_A, B_B };
typedef unsigned short word;
enum by_name : word { N_A = 65535 };
enum by_typeof : typeof(1ull) { T_A = ~0ull };

static void enums(void)
{
    CHECK(sizeof(enum small) == 1 && S_B == 251 && sizeof(enum wide) == 8 && W_A >> 40 == 1);
    CHECK(sizeof(enum by_unsigned) == 4 && U_A > 0 && sizeof(enum by_short) == 2 && H_A < 0);
    CHECK(sizeof(enum by_int) == 4 && sizeof(enum by_signed) == 1 && G_A == -128);
    CHECK(sizeof(enum by_const) == 4 && sizeof(enum by_bool) == 1 && B_B == 1);
    CHECK(sizeof(enum by_name) == 2 && N_A == 65535 && T_A == ~0ull);
}

static int statement_attributes(int k)
{
    if (k > 3) [[maybe_unused]] k++;
    else [[maybe_unused]] k--;
    [[maybe_unused]] switch (k) {
    case 2: k += 10; [[fallthrough]];
    case 5: k += 100; [[fallthrough]];
    default: k += 1000;
    }
    return k;
}

int main(void)
{
    strings();
    identifiers();
    tokens();
    date();
    packs();
    enums();
    CHECK(statement_attributes(3) == 1112 && statement_attributes(4) == 1105);
    printf(bad ? "%d wrong\n" : "all right\n", bad);
    return 0;
}
