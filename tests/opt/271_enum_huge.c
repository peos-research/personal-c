/* enumerations with values above LLONG_MAX: their type is unsigned long, not int with a value of -1 */
int printf(const char *, ...);

enum all { NONE, ALL = 0xffffffffffffffff };
enum top { TOP = 0x8000000000000000, NEXT, SMALL = 3 };
enum word { WORD = 0xffffffff, SIGNED = 0x7fffffff };
enum minus { MINUS = -1, LARGE = 0x7fffffffffffffff };
enum negative { NEGATIVE = -1L, ZERO };

static int kind(enum top t)
{
    switch (t) {
    case TOP: return 1;
    case NEXT: return 2;
    case SMALL: return 3;
    }
    return 0;
}

int main(void)
{
    volatile enum all all = ALL;
    volatile enum top next = NEXT;
    printf("sizes %d %d %d %d %d\n", (int)sizeof(enum all), (int)sizeof(enum top), (int)sizeof(enum word), (int)sizeof(enum minus), (int)sizeof(enum negative));
    printf("above 0: %d %d %d %d\n", ALL > 0, TOP > 0, all > 0, next > 0);
    printf("values %llx %llx %llx\n", (unsigned long long)all, (unsigned long long)next, (unsigned long long)ALL);
    printf("divided %llx %llx\n", (unsigned long long)(ALL / 16), (unsigned long long)(all / 16));
    printf("kinds %d %d %d %d\n", kind(TOP), kind(next), kind(SMALL), kind((enum top)4));
    printf("others %d %d %d\n", MINUS < 0, NEGATIVE < 0, WORD > SIGNED);
    return 0;
}
