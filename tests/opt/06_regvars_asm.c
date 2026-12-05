/* OPTI_REGVARS and inline asm: an asm that clobbers rbx and r12-r15
   between uses of many locals, asm asking for rbx by name ("b") or by a
   class that has it ("q"), register asm variables, locals as "r", "+r",
   "=r" and "0" operands (in registers) and as "m", "+m", "g" operands
   (their address: in memory), many register operands at once. x86_64
   only; elsewhere the same values are computed in C. The expected output
   is gcc's (-O0). */
#include <stdio.h>

static unsigned long hash = 5381;
static void mix(unsigned long v) { hash = hash * 33 + v; }

#if defined __x86_64__
#define CLOBBER(reg) __asm__ volatile("mov $-1, %%" reg ::: reg)
#else
#define CLOBBER(reg) ((void)0)
#endif

/* each callee-saved register clobbered while locals are live */
static long clobbers(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, i;
    for (i = 0; i < n; i++) {
        a += i;
        CLOBBER("rbx");
        b += a;
        CLOBBER("r12");
        c += b;
        CLOBBER("r13");
        d += c;
        CLOBBER("r14");
        e += d;
        CLOBBER("r15");
        mix(a ^ b ^ c ^ d ^ e);
    }
    return a + b + c + d + e;
}

/* rbx by name, and the four-register class */
static long by_name(int n)
{
    long s = 0, t = 1, i;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        long r;
        __asm__("lea 1(%1), %0" : "=b"(r) : "b"(i));
        s += r;
        {
            unsigned char q = (unsigned char)i;
            __asm__("addb $3, %0" : "+q"(q));
            t += q;
        }
#else
        s += i + 1;
        t += (unsigned char)((unsigned char)i + 3);
#endif
    }
    return s * 1000 + t;
}

/* locals as register operands, in and out, tied */
static long reg_operands(int n)
{
    long x = 3, y = 5, z = 0, i;
    unsigned u = 7;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        __asm__("add %1, %0" : "+r"(x) : "r"(y));
        __asm__("lea (%1,%2), %0" : "=r"(z) : "r"(x), "r"(i));
        __asm__("imul $3, %0" : "=r"(u) : "0"(u));
#else
        x += y;
        z = x + i;
        u *= 3;
#endif
        y ^= z;
    }
    return x + y + z + u;
}

/* locals as memory operands: their address */
static long mem_operands(int n)
{
    long x = 3, y = 0, i;
    int k = 1;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        __asm__("addq $2, %0" : "+m"(x));
        __asm__("mov %1, %0" : "=r"(y) : "m"(x));
        __asm__("addl %1, %0" : "+g"(k) : "ri"(1));
#else
        x += 2;
        y = x;
        k += 1;
#endif
        y += k;
    }
    return x * 100 + y + k;
}

/* many register operands at once, with many locals live */
static long pressure(int n)
{
    long a = 1, b = 2, c = 3, d = 4, e = 5, f = 6, g = 7, h = 8, r = 0, i;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        __asm__("mov %1, %0\n\tadd %2, %0\n\tadd %3, %0\n\tadd %4, %0\n\tadd %5, %0\n\t"
                "add %6, %0\n\tadd %7, %0\n\tadd %8, %0"
                : "=&r"(r) : "r"(a), "r"(b), "r"(c), "r"(d), "r"(e), "r"(f), "r"(g), "r"(h));
#else
        r = a + b + c + d + e + f + g + h;
#endif
        a += r & 7; b += a; c += b; d += c; e += d; f += e; g += f; h += g;
    }
    return r + a + h;
}

/* register asm variables (pecc keeps them in the frame but binds them to
   their registers as operands) */
static long regvar_asm(int n)
{
    long s = 0, i;
    for (i = 0; i < n; i++) {
#if defined __x86_64__
        register long x __asm__("rbx") = i * 3;
        register long y __asm__("r12") = i + 1;
        __asm__("add %1, %0" : "+r"(x) : "r"(y));
        s += x;
#else
        s += i * 3 + i + 1;
#endif
    }
    return s;
}

int main(void)
{
    long c = clobbers(20);
    printf("clobbers %ld %lu\n", c, hash);
    printf("by_name %ld reg %ld mem %ld\n", by_name(10), reg_operands(9), mem_operands(8));
    printf("pressure %ld regvar %ld\n", pressure(12), regvar_asm(10));
    return 0;
}
