/* Inline asm among the optimizations: register operands in the registers
   OPTI_REGS gives to expressions (rsi, rdi, r8-r10), clobbers of them
   while values are live, memory operands at base + index * scale
   (OPTI_ADDR), asm inside expressions and loops. x86_64 only; elsewhere the
   same output from C. The expected output is gcc's. */
#include <stdio.h>

static long arr[8] = { 1, 2, 3, 4, 5, 6, 7, 8 };
static int iarr[8] = { 10, 20, 30, 40, 50, 60, 70, 80 };

#if defined __x86_64__
static long add_si_di(long a, long b)
{
    long r;
    __asm__("mov %1, %0\n\tadd %2, %0" : "=&r"(r) : "S"(a), "D"(b));
    return r;
}

/* clobbers every register OPTI_REGS adds, values live across it */
static long clobber(long a, long b, long c, long d, long e)
{
    long x = a * b + c, y = d - e, z = a ^ e;
    __asm__ volatile("xor %%esi, %%esi\n\txor %%edi, %%edi\n\txor %%r8d, %%r8d\n\t"
                     "xor %%r9d, %%r9d\n\txor %%r10d, %%r10d\n\txor %%r11d, %%r11d"
                     ::: "rsi", "rdi", "r8", "r9", "r10", "r11");
    return x * 3 + y * 5 + z * 7 + (a + b + c + d + e);
}

/* an element as a memory operand, its address made of registers */
static long elem(long *p, int i)
{
    long r;
    __asm__("mov %1, %0" : "=r"(r) : "m"(p[i]));
    return r;
}

static void elem_inc(int *p, long i)
{
    __asm__("incl %0" : "+m"(p[i + 1]));
}

/* asm in the middle of an expression with registers in use */
static long mixed(long a, long b, long c)
{
    long r = (a + b) * (c - a) + ({ long t; __asm__("lea (%1,%2,2), %0" : "=r"(t) : "r"(a), "r"(c)); t; })
        + (b - c) * (a + c);
    return r;
}

static int many_r(int a, int b, int c, int d, int e, int f, int g)
{
    int r;
    __asm__("mov %1, %0\n\tadd %2, %0\n\tadd %3, %0\n\tadd %4, %0\n\tadd %5, %0\n\tadd %6, %0\n\tadd %7, %0"
            : "=&r"(r) : "r"(a), "r"(b), "r"(c), "r"(d), "r"(e), "r"(f), "r"(g));
    return r * 2 + a - g;
}
#else
static long add_si_di(long a, long b) { return a + b; }
static long clobber(long a, long b, long c, long d, long e)
{
    long x = a * b + c, y = d - e, z = a ^ e;
    return x * 3 + y * 5 + z * 7 + (a + b + c + d + e);
}
static long elem(long *p, int i) { return p[i]; }
static void elem_inc(int *p, long i) { p[i + 1]++; }
static long mixed(long a, long b, long c) { return (a + b) * (c - a) + (a + c * 2) + (b - c) * (a + c); }
static int many_r(int a, int b, int c, int d, int e, int f, int g) { int r = a + b + c + d + e + f + g; return r * 2 + a - g; }
#endif

int main(void)
{
    long s = 0;
    int i;
    for (i = 0; i < 8; i++) {
        s += add_si_di(arr[i], i) * clobber(i, arr[i], arr[7 - i], i * i, -i) + elem(arr, i) + elem(arr, 7 - i);
        elem_inc(iarr, i - 1);
        s = s * 3 + mixed(arr[i], i, arr[(i + 3) & 7]) + many_r(i, 1, 2, 3, 4, 5, iarr[i]);
    }
    printf("%ld\n", s);
    for (i = 0; i < 8; i++)
        printf("%d ", iarr[i]);
    printf("\n");
    return 0;
}
