/* A dense switch whose cases run code: one jump through a table of
   offsets in .rodata, the values no case takes and those out of range to
   the default. Cases that call, fall through, share a body (case ranges,
   several labels), pass values on (an edge's moves before the jump to
   the case), a switch in a loop (an interpreter's), nested switches, a
   64-bit and a char value, negative cases, many values live across it, a
   switch of more than 8 cases (pecc's binary search without the IR). Every
   value around the cases is tried. The expected output is gcc's. */
#include <stdio.h>

static int calls;
__attribute__((noinline)) static int g(int x) { calls++; return x * 3 + 1; }

__attribute__((noinline)) static int callcases(int x)
{
    switch (x) {
    case 0: return g(1);
    case 1: return g(7) + 3;
    case 2: return g(3) * 2;
    case 3: return g(9) - 1;
    case 4: return g(x + 4);
    case 5: return g(2) ^ 5;
    case 6: return g(13);
    case 7: return g(x) - x;
    default: return 0;
    }
}

__attribute__((noinline)) static int fall(int x, int y)
{
    int r = 0;
    switch (x) {
    case 10: r += y;
    case 11: r *= 3;
    case 12: r ^= 0x55; break;
    case 13 ... 16: r = g(y); break;
    case 18: case 20: r = -y; break;
    case 21: return g(x);
    default: r = 1000;
    }
    return r + x;
}

__attribute__((noinline)) static long wide(long x, long a, long b)
{
    switch (x) {
    case -4: a += b; break;
    case -3: a -= g((int)b); break;
    case -2: a *= b; break;
    case -1: a ^= b; break;
    case 0: a = b; break;
    case 1: b = a; break;
    case 2: a <<= 1; break;
    case 3: b -= a; break;
    case 4: a = g((int)a); break;
    default: a = -a;
    }
    return a * 7 + b;
}

__attribute__((noinline)) static int chars(const char *s)
{
    int n = 0, d = 0;
    for (; *s; s++)
        switch (*s) {
        case '0': case '1': case '2': case '3': case '4':
        case '5': case '6': case '7': case '8': case '9': n = n * 10 + (*s - '0'); break;
        case '+': d += n, n = 0; break;
        case '-': d -= n, n = 0; break;
        case '*': d *= n ? n : 1, n = 0; break;
        case ':': d = g(d); break;
        case ';': d ^= 0x1234; break;
        default: d += 1000;
        }
    return d + n;
}

/* an interpreter's loop: values carried in registers around the switch */
__attribute__((noinline)) static long vm(const unsigned char *code, int n)
{
    long acc = 0, x = 1, y = 2, z = 3, w = 4;
    for (int pc = 0; pc < n; pc++) {
        switch (code[pc]) {
        case 0: acc += x; break;
        case 1: acc -= y; x++; break;
        case 2: acc *= 3; y += x; break;
        case 3: z = acc; break;
        case 4: acc = z + w; w--; break;
        case 5: x = g((int)acc & 255); break;
        case 6: { long t = x; x = y; y = t; } break;
        case 7: acc ^= w << 3; break;
        case 8: if (acc > 100) acc /= 2; break;
        case 9: z += y * x; break;
        case 11: w = acc & 15; break;
        default: acc++;
        }
    }
    return acc + x * 3 + y * 5 + z * 7 + w * 11;
}

__attribute__((noinline)) static int nested(int a, int b)
{
    switch (a) {
    case 0: case 1:
        switch (b) {
        case 0: return 1; case 1: return g(2); case 2: return g(3); case 3: return 4; case 4: return g(5); default: return 6;
        }
    case 2: return g(a + b);
    case 3: return b;
    case 4: return g(b) * 2;
    case 5: return a - b;
    case 6: return g(a * b);
    case 7: return a * 3;
    default: return -1;
    }
}

/* many values live across it */
__attribute__((noinline)) static long pressure(const long *p, int k)
{
    long a = p[0], b = p[1], c = p[2], d = p[3], e = p[4], f = p[5], h = p[6], i = p[7];
    switch (k) {
    case 0: a = g((int)b); break;
    case 1: b = c + d; break;
    case 2: c = g((int)e) + f; break;
    case 3: d = h * i; break;
    case 4: e = a - i; break;
    case 5: f = g(3); break;
    case 6: h = a ^ b; break;
    case 7: i = g((int)c) - d; break;
    case 8: a = b = c; break;
    }
    return a + 2 * b + 3 * c + 5 * d + 7 * e + 11 * f + 13 * h + 17 * i;
}

int main(void)
{
    long h = 0;
    int x, y;
    static const unsigned char code[] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 255, 2, 2, 5, 0, 9, 8, 4, 7, 3, 1, 6, 11, 13, 5, 2, 8 };
    long p[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
    for (x = -8; x < 30; x++) {
        h = h * 31 + callcases(x) + fall(x, x * 3) + wide(x, x + 1, 5) + wide((long)x << 32, 1, 2) + pressure(p, x);
        for (y = -2; y < 7; y++)
            h = h * 31 + nested(x, y);
    }
    h = h * 31 + chars("12+34*5-6:;7a8") + chars("") + chars(":::99;");
    h = h * 31 + vm(code, sizeof code);
    printf("%lx %d\n", h, calls);
    return 0;
}
