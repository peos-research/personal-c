/* Switches at the edges of a table: 256 cases (more than pecc's binary
   search splits), unsigned values next to 0xffffffff and a span that
   wraps past it, a 64-bit value whose low 32 bits match a case (it must
   not), GNU case ranges, cases of 1024 values apart (too far), a span of
   exactly 1024 values, the value loaded from memory and used after, a
   switch in a function called once (inlined) and in a recursive one. The
   expected output is gcc's. */
#include <stdio.h>

#define C4(n) case n: r = n * 7 + 1; break; case n + 1: r = g(n); break; case n + 2: r ^= n; break; case n + 3: r = -n; break;
#define C16(n) C4(n) C4(n + 4) C4(n + 8) C4(n + 12)
#define C64(n) C16(n) C16(n + 16) C16(n + 32) C16(n + 48)

static int calls;
__attribute__((noinline)) static int g(int x) { calls++; return x * 5 - 3; }

__attribute__((noinline)) static int big(int x)
{
    int r = x;
    switch (x) {
    C64(0) C64(64) C64(128) C64(192)
    default: r = 99999;
    }
    return r;
}

__attribute__((noinline)) static int unsig(unsigned x)
{
    switch (x) {
    case 0xfffffffdu: return 1;
    case 0xfffffffeu: return g(2);
    case 0xffffffffu: return 3;
    case 0: return g(4);
    case 1: return 5;
    case 2: return g(6);
    case 3: return 8;
    case 4: return g(9);
    case 5: return g(10);
    case 6: return g(11) + 1;
    default: return 7;
    }
}

__attribute__((noinline)) static int low32(long long x)
{
    switch (x) {
    case 1: return g(1); case 2: return 2; case 3: return g(3); case 4: return 4; case 5: return g(5);
    case 6: return 6;
    case 7: return g(7); case 8: return 8; case 9: return g(9) * 2; case 10: return g(10) ^ 1;
    default: return 0;
    }
}

__attribute__((noinline)) static int ranges(int c)
{
    switch (c) {
    case 'a' ... 'f': return g(c - 'a');
    case 'A' ... 'F': return c - 'A' + 10;
    case '0' ... '9': return g(c);
    case 'g': return -1;
    case 'x': return -2;
    default: return -3;
    }
}

__attribute__((noinline)) static int apart(int x)
{
    switch (x) {
    case 0: return g(0); case 1024: return 1; case 2048: return g(2); case 3072: return 3; case 4096: return g(4);
    case 5000: return 5;
    default: return 6;
    }
}

__attribute__((noinline)) static int span1024(int x)
{
    switch (x) {
    case 0: return g(1); case 1: return 2; case 2: return g(3); case 3: return 4;
    case 1023: return g(5); case 1022: return 6;
    default: return 7;
    }
}

__attribute__((noinline)) static int fromload(const unsigned char *p, int *o)
{
    int r;
    switch (*p) {
    case 10: r = g(1); break; case 11: r = 2; break; case 12: r = g(3); break; case 13: r = 4; break;
    case 14: r = g(5); break; case 15: r = 6; break; case 16: r = g(7); break; case 17: r = 8; break; case 18: r = g(9); break; case 19: r = g(*p * 2); break; default: r = *p;
    }
    *o = *p + r;
    return r;
}

static int once(int x)
{
    switch (x & 7) {
    case 0: return g(x); case 1: return x + 1; case 2: return g(x * 2); case 3: return x - 3;
    case 4: return g(-x); case 5: return 5; case 6: return g(6); default: return 77;
    }
}

__attribute__((noinline)) static int rec(int x, int d)
{
    if (d > 6)
        return x;
    switch (x % 6) {
    case 0: return rec(x + 1, d + 1) + 1;
    case 1: return rec(x * 2, d + 1) - 2;
    case 2: return g(x) + rec(x + 3, d + 1);
    case 3: return rec(x - 1, d + 1) ^ 3;
    case 4: return rec(x + 5, d + 1) * 2;
    case 5: return d;
    default: return -x;
    }
}

int main(void)
{
    long h = 0;
    int x, o;
    unsigned char b[1];
    for (x = -5; x < 300; x++)
        h = h * 31 + big(x);
    for (x = -10; x < 10; x++) {
        h = h * 31 + unsig((unsigned)x) + unsig(0xfffffff0u + x);
        h = h * 31 + low32(x) + low32(x + 0x100000000LL) + low32(-0x100000000LL + x);
    }
    for (x = 0; x < 128; x++)
        h = h * 31 + ranges(x);
    for (x = -2; x < 5100; x += 512)
        h = h * 31 + apart(x) + apart(x - x % 1024) + span1024(x % 1100) + span1024(1023) + span1024(1024);
    for (x = 0; x < 30; x++) {
        b[0] = (unsigned char)x;
        h = h * 31 + fromload(b, &o) + o;
    }
    h = h * 31 + once(h & 255);
    for (x = 0; x < 12; x++)
        h = h * 31 + rec(x, 0);
    printf("%lx %d\n", h, calls);
    return 0;
}
