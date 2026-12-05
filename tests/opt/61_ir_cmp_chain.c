/* IR.19: chains of equality tests of one value against constants that go
   one way, made one range check and one bit test of a mask (html_space's
   c == ' ' || c == '\t' || ...), and the extensions a char takes through
   int and back left out (a char compared with a constant as its byte).
   Every width, constants below zero, spans of 63, 64 and 65 (65: the first
   test left, the three after it one), values in and out of the range and far from it, != chains,
   a chain whose way passes a value, a chain of two (left as it was). The
   expected output is gcc's. */
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>

__attribute__((noinline)) static bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

__attribute__((noinline)) static bool notspace(signed char c)
{
    return c != ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f';
}

__attribute__((noinline)) static int neg(int x)
{
    if (x == -3 || x == -1 || x == 0 || x == 7 || x == 20)
        return 1;
    return 2;
}

__attribute__((noinline)) static int span63(unsigned x)
{
    return x == 100 || x == 120 || x == 163 || x == 140;
}

__attribute__((noinline)) static int span64(uint64_t x)
{
    return x == 1000 || x == 1063 || x == 1030 || x == 1001;
}

__attribute__((noinline)) static int span65(uint64_t x)
{
    return x == 1000 || x == 1064 || x == 1030 || x == 1001;
}

__attribute__((noinline)) static int wide(int64_t x)
{
    return x == INT64_MIN + 1 || x == INT64_MIN + 3 || x == INT64_MIN + 2;
}

__attribute__((noinline)) static int u16(uint16_t x)
{
    return x == 0xfffe || x == 0xffff || x == 0xfff0 || x == 0xffc0;
}

__attribute__((noinline)) static int pass(int x, int y)
{
    int r = y;
    if (x == 'a' || x == 'e' || x == 'i' || x == 'o' || x == 'u')
        r = y * 3 + x;
    return r + 1;
}

__attribute__((noinline)) static int two(int x)
{
    return x == 5 || x == 9;
}

int main(void)
{
    unsigned long h = 0;
    for (int i = -300; i < 300; i++) {
        h = h * 31 + space((char)i) + 2 * notspace((signed char)i) + 4 * neg(i) + 8 * span63((unsigned)i + 90);
        h = h * 31 + span64((uint64_t)i + 990) + 2 * span65((uint64_t)i + 990) + 4 * two(i);
        h = h * 31 + wide(INT64_MIN + 3 - i) + 2 * u16((uint16_t)(0xffd0 + i)) + (unsigned)pass(i + 100, i);
    }
    printf("%lx %d %d %d\n", h, neg(-3), span63(4000000000u), u16(0xfffe));
    return 0;
}
