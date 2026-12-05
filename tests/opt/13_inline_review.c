/* OPTI_INLINE, the review's cases (pecc, not upstream): f15, from a
   generated program, where the parameters' slots of an expansion were given
   back while a value saved below them was on the stack (the left operand
   of *, a ?: saved during f1's arguments); leaf, a leaf with an expansion
   (OPTI_LEAFREGS; code.sh compiles code.c at every -fopt-limit) */
#include <stdio.h>
static int arr[8] = { 3, -1, 7, 100, -50, 9, 0, 12345 };
static long long g0 = 5, g1 = -7; static unsigned g2 = 3000000000u; static int g3 = 77;
static volatile int g4 = 3; static struct { int x; unsigned char y; } st = { 9, 200 };
static unsigned long long sum;
static void out(double v) { sum = sum * 31 + (unsigned long long)(long long)v; }
static signed char f0(void) { return (signed char)((78 != g3)); }
static signed char f1(_Bool p0, signed char p1, const int * p2, _Bool p3) { return f0(); }
static int f2(int p0, long p1, unsigned short p2, long p3) { return (int)((arr[((arr[((-(p2))) & 7] & arr[(((unsigned long long)(-2075089524) << ((39) & 63))) & 7])) & 7] & 83)); }
static unsigned char f3(long p0) { return ((unsigned long long)(((f1((p0 & p0), 15, arr + 3, (13 != -41)) >= p0))) << ((f2(((unsigned)(f1(p0, (p0 && -97), arr + 1, (!(p0)))) / ((unsigned)(g0) | 1)), arr[((p0 * p0)) & 7], ((7) >= g4), ((-(p0))))) & 63)); }
static _Bool f4(long long p0) { return f3((unsigned long long)(87)); }
static unsigned char f5(void) { return f0(); }
static int f6(_Bool p0, unsigned char p1, unsigned char p2) { return (int)(((unsigned)(g1) / ((unsigned)(p2) | 1))); }
static unsigned f7(short p0, signed char p1, double p2) { return ((long long)p2 * p0); }
static unsigned f8(long p0, double p1) { return 73; }
static long f9(short p0, signed char p1) { return arr[((63 < p1)) & 7]; }
static unsigned f10(unsigned short p0, unsigned char p1, short p2, unsigned short p3) { return (((arr[(((unsigned)(p0) % ((unsigned)(p0) | 1))) & 7] ^ g2) ? (p3 ? 1163489576 : (p3 ^ 83)) : (p2 ^ arr[((p1 && p0)) & 7])) - (short)((g0 != arr[(p0) & 7]))); }
static long f11(short p0, unsigned long long p1, signed char p2, _Bool p3) { return ((arr[((p0 & p0)) & 7] - (unsigned char)((p0 < p2)))); }
static inline short f12(void) { return arr[((27 * g4)) & 7]; }
static inline int f13(int p0, _Bool p1) { return f8(((unsigned)((p1)) / ((unsigned)(p0) | 1)), f2((p1 >= p1), (~(p1)), (p1 >= p1), (90 | 89))); }
static unsigned f14(double p0) { return (unsigned)((long long)p0); }
static short f15(void) { return ((arr[((-22 - 25)) & 7] ? ((unsigned)(f13(((unsigned)(22) / ((unsigned)(9) | 1)), 47)) % ((unsigned)((((unsigned)(40) / ((unsigned)(6) | 1)))) | 1)) : ((23 ? (26 < -70) : ((unsigned)(46) % ((unsigned)(44) | 1))) + g0)) * f1(((unsigned)(st.y) / ((unsigned)(f6(((unsigned long long)(14) >> ((37) & 63)), (16 - 0), (602394469 == 9))) | 1)), ((42 >= 11)), arr + 0, (g4 - 43))); }
static unsigned rotr32(unsigned x, int n) { return (x >> n) | (x << (32 - n)); }
static unsigned leaf(const unsigned *v, int n)
{
    unsigned a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8;
    for (int i = 0; i < n; i++) {
        a += rotr32(b ^ v[i], 7); b += c; c ^= d; d += e; e ^= f; f += g; g ^= h; h += a;
    }
    return a ^ b ^ c ^ d ^ e ^ f ^ g ^ h;
}

int main(void)
{
    unsigned v[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    printf("%d %u %llu\n", f15(), leaf(v, 8), sum);
    return 0;
}
