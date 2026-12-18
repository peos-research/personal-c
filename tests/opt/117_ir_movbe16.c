/* A 16-bit byte-swapped load or store where the level has MOVBE (v3):
   movbe m16 and movzwl, movbe %r16 (xs_movbe16); bswap and a shift
   below. Loads and stores of an array, a value with bits above its low
   16 stored, a swapped load read twice, a swapped value read again
   besides its store. The expected output is gcc's. */
#include <stdio.h>

#define NI __attribute__((noinline)) static

NI unsigned short ld16(const unsigned short *p) { return __builtin_bswap16(*p); }
NI void st16(unsigned short *p, unsigned short v) { *p = __builtin_bswap16(v); }
NI void st16w(unsigned short *p, unsigned v) { *p = __builtin_bswap16(v); }
NI unsigned ldsum(const unsigned short *p, int n)
{
    unsigned s = 0;
    for (int i = 0; i < n; i++)
        s += __builtin_bswap16(p[i]);
    return s;
}
NI void stall(unsigned short *p, const unsigned short *q, int n)
{
    for (int i = 0; i < n; i++)
        p[i] = __builtin_bswap16(q[i] + 1);
}
NI unsigned twice(const unsigned short *p) { unsigned short x = __builtin_bswap16(*p); return x * 3 + x; }
NI unsigned keep(unsigned short *p, unsigned short v) { unsigned short x = __builtin_bswap16(v); *p = x; return x + 1; }

int main(void)
{
    unsigned short a[6] = { 0, 0x1234, 0xff00, 0x00ff, 0xffff, 0x8001 }, b[6];
    int i;
    for (i = 0; i < 6; i++)
        printf("%x ", ld16(&a[i]));
    printf("\n%x %x\n", ldsum(a, 6), twice(&a[1]));
    stall(b, a, 6);
    for (i = 0; i < 6; i++)
        printf("%x ", b[i]);
    st16(&b[0], 0xabcd);
    st16w(&b[1], 0x12345678);
    printf("\n%x %x %x\n", b[0], b[1], keep(&b[2], 0x0102));
    printf("%x\n", b[2]);
    return 0;
}
