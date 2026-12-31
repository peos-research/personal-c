/* constexpr objects of __int128 are constants, and an integer or floating
   constant is taken by every type that holds its value exactly */
int printf(const char *, ...);

constexpr __int128 big = ((__int128)1 << 100) + 5;
constexpr unsigned __int128 all = ~(unsigned __int128)0;
constexpr __int128 less = -7;
constexpr struct { char c; __int128 v[2]; } in = { 1, { 2, (__int128)3 << 64 } };
constexpr unsigned long long top = 0x1p63, most = (unsigned __int128)0xffffffffffffffff;
constexpr double wide = (__int128)1 << 90;
constexpr __int128 back = 0x1p90;
constexpr long long small = (__int128)-9;
constexpr struct { unsigned long long a : 40; } bits = { (__int128)1 << 39 };
static_assert(big >> 100 == 1 && (int)big == 5);
static_assert(all == (unsigned __int128)-1 && all >> 127 == 1);
static_assert(less < 0 && less == -7 && less * less == 49);
static_assert(in.v[1] >> 64 == 3 && in.v[0] == 2);
static_assert(top == 1ull << 63 && most + 1 == 1 + (unsigned long long)-1 && wide == 0x1p90);
static_assert(back >> 90 == 1 && small == -9 && bits.a == 1ull << 39);
static int sized[(int)(big >> 98)];

int main(void)
{
    constexpr __int128 here = big - 4;
    static_assert(here >> 100 == 1);
    volatile int n = 1;
    printf("%d %d %d %d\n", (int)(big >> 98), (int)sizeof(sized), (int)less, (int)(here * n));
    printf("%llx %llx %g %d\n", top, (unsigned long long)(in.v[n] >> 64), wide, (int)(all >> 120));
    return 0;
}
