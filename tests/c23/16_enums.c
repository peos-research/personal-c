/* C23 enumerations: fixed underlying types, constants of types other than
   int (during and after the list), compatibility of the same enum */
#include <stdio.h>
#include <stdint.h>

enum E1 : unsigned char { E1A, E1B = 255 };
enum E2 : long long;
enum E2 : long long { E2A = -1, E2B = 1LL << 40 };

enum Big { BA, BB = 0x7fffffff, BC };            /* BC does not fit int */
enum Neg { NA = -1, NB = 0x7fffffff, NC };       /* nor int, nor unsigned */
enum Small { SA, SB = 0x7fffffff };              /* fits int */

enum During {
    DA,
    DB = INT64_MIN,
    DC,
    DD = 0,
    DSA = sizeof(DA),   /* int */
    DSB = sizeof(DB),   /* the type of INT64_MIN */
    DSC = sizeof(DC),
    DSD = sizeof(DD),   /* int again */
};

int main(void)
{
    static_assert(sizeof(enum E1) == 1 && sizeof(enum E2) == 8);
    static_assert(_Generic(E1B, enum E1: 1, default: 0)); /* fixed type: the enum's */
    static_assert(_Generic(SA, int: 1, default: 0));
    static_assert(_Generic(BB, unsigned int: 1, default: 0));
    static_assert(_Generic(NA, long: 1, long long: 1, default: 0));
    static_assert(DSA == 4 && DSB == 8 && DSC == 8 && DSD == 4);
    static_assert(sizeof(DA) == 8); /* after the list */
    enum { X } x;
    enum { Y } y;
    static_assert(_Generic(x, typeof(y): 0, default: 1)); /* two types */
    printf("%d %lld %u %ld\n", (int)E1B, (long long)E2B, (unsigned)BC, (long)NC);
    return 0;
}
