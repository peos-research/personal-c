/* The operands of asm statements: each constraint letter, modifier and place an
   operand can have, register variables, pairs, structs, floats, clobbers in
   joined strings, asm goto */
int printf(const char *, ...);

static int checks, wrong;
static void is(const char *what, unsigned long got, unsigned long want)
{
    checks++;
    if (got != want)
        wrong++, printf("%s: %#lx, not %#lx\n", what, got, want);
}

struct s1 { signed char c; };
struct s2 { short s; };
struct s4 { int i; };
struct s8 { int a, b; };

static int g = 40, table[4] = { 5, 6, 7, 8 };

static void __attribute__((noinline)) letters(int v, long w)
{
    int r;
    long l;
    unsigned char c;
    __asm__("movb %b1, %b0" : "=q"(c) : "q"(v));
    is("q", c, (unsigned char)v);
    __asm__("movb %h1, %b0" : "=Q"(c) : "Q"(v));
    is("Q", c, (unsigned char)(v >> 8));
    __asm__("movl (%1), %0" : "=R"(r) : "p"(&v), "m"(v));
    is("p", (unsigned)r, (unsigned)v);
    __asm__("addl %2, %0" : "=r"(r) : "0"(v), "I"(31));
    is("I", (unsigned)r, (unsigned)v + 31);
    __asm__("addl %2, %0" : "=r"(r) : "0"(v), "Ir"(v));
    is("Ir", (unsigned)r, (unsigned)v * 2);
    __asm__("leal (,%1,2), %0; addl %2, %0" : "=&r"(r) : "r"(v), "M"(3));
    is("M", (unsigned)r, (unsigned)v * 2 + 3);
    __asm__("addl %2, %0" : "=r"(r) : "0"(v), "N"(200));
    is("N", (unsigned)r, (unsigned)v + 200);
    __asm__("addq %2, %0" : "=r"(l) : "0"(w), "e"(-5L));
    is("e", l, w - 5);
    __asm__("movq %1, %0" : "=r"(l) : "n"(-6L));
    is("n", l, -6L);
    __asm__("movabsq %1, %0" : "=r"(l) : "i"(0x123456789abcdefL));
    is("i", l, 0x123456789abcdefL);
    __asm__("addl %1, %0" : "+m"(g) : "g"(2));
    is("g, constant", g, 42);
    __asm__("addl %1, %0" : "+r"(g) : "g"(v));
    is("g, variable", (unsigned)g, 42u + v);
    __asm__("subl %1, %0" : "+o"(g) : "r"(v));
    is("o", g, 42);
    __asm__("subl $2, %0" : "=g"(g) : "0"(g));
    is("=g", g, 40);
    __asm__("lea (%q1,%2), %0" : "=S"(l) : "D"(3L), "c"(w));
    is("S, D, c", l, w + 3);
    __asm__("mov %1, %0; add %2, %0" : "=&b"(l) : "d"(w), "a"(4L));
    is("b, d, a", l, w + 4);
    __asm__("mov %[in], %[out]; add %[more], %[out]" : [out] "=&r"(l) : [in] "r"(w), [more] "ri"(9L));
    is("names", l, w + 9);
    __asm__("add $1, %[both]" : [both] "=r"(l) : "[both]"(w));
    is("tied by its name", l, w + 1);
    __asm__("{movl %1, %0|mov %0, %1}; {add|%| %} a|b}l {$1, |}%0" : "=r"(r) : "r"(v));
    is("dialects", (unsigned)r, (unsigned)v + 1);
}

/* each width of each register, by its modifier */
static void __attribute__((noinline)) widths(unsigned long w)
{
    register unsigned long r9v __asm__("r9") = w;
    unsigned long l;
    unsigned char b;
    unsigned short s;
    unsigned int i;
    __asm__("movb %b1, %0" : "=m"(b) : "r"(r9v));
    is("%b, r9", b, (unsigned char)w);
    __asm__("movw %w1, %0" : "=m"(s) : "r"(r9v));
    is("%w, r9", s, (unsigned short)w);
    __asm__("movl %k1, %0" : "=m"(i) : "r"(r9v));
    is("%k, r9", i, (unsigned)w);
    __asm__("movq %q1, %0" : "=m"(l) : "r"(r9v));
    is("%q, r9", l, w);
    __asm__("movb %b1, %0" : "=m"(b) : "D"(w));
    is("%b, rdi", b, (unsigned char)w);
    __asm__("movw %w1, %0" : "=m"(s) : "S"(w));
    is("%w, rsi", s, (unsigned short)w);
    __asm__("movl %k1, %0" : "=m"(i) : "d"(w));
    is("%k, rdx", i, (unsigned)w);
    __asm__("mov %1, %0" : "=r"(b) : "r"((unsigned char)w));
    is("char", b, (unsigned char)w);
    __asm__("mov %1, %0" : "=r"(s) : "r"((unsigned short)w));
    is("short", s, (unsigned short)w);
    __asm__("mov $%c1, %0; add $%n2, %0" : "=r"(l) : "i"(70), "i"(30));
    is("%c, %n", l, 40);
    __asm__("lea %c1(%%rip), %0" : "=r"(l) : "i"(&g));
    is("%c, symbol", l, (unsigned long)&g);
    __asm__("lea %P1(%%rip), %0" : "=r"(l) : "i"(&table[2]));
    is("%P, symbol", l, (unsigned long)&table[2]);
    __asm__("movl %1, %0" : "=r"(i) : "m"(table[3]));
    is("m, symbol", i, 8);
    __asm__("mov %1, %0" : "=r"(l) : "m"("text"[0]));
    is("m, string", l & 0xffffffff, 0x74786574);
}

/* what an operand can be: through pointers, of every type a register holds */
static void __attribute__((noinline)) places(int *p, struct s8 *q, unsigned __int128 *w, double *d, char **s)
{
    __asm__("addl $1, %0" : "+m"(*p));
    __asm__("addl $1, %0" : "+r"(*p));
    __asm__("leal 1(%1), %0" : "=r"(*p) : "r"(*p));
    is("*p", *p, 13);
    struct s8 t;
    __asm__("rorq $32, %0" : "=r"(t) : "0"(*q));
    is("struct of 8", t.a * 100 + t.b, 201);
    __asm__("rorq $32, %0" : "+r"(*q));
    is("*struct of 8", q->a * 100 + q->b, 201);
    struct s1 a = { -3 };
    struct s2 b = { -300 };
    struct s4 c = { -70000 };
    __asm__("neg %0" : "+r"(a));
    __asm__("neg %0" : "+r"(b));
    __asm__("neg %0" : "+r"(c));
    is("structs", a.c + b.s + c.i, 3 + 300 + 70000);
    float f = 1.0f;
    __asm__("addl $0x800000, %0" : "+r"(f));    /* (the exponent) */
    is("float", (int)f, 2);
    __asm__("btcq $63, %0" : "+r"(*d));
    is("double", (long)*d, -8);
    _Bool yes = 0;
    __asm__("xorb $1, %0" : "+r"(yes));
    is("bool", yes, 1);
    __asm__("add $1, %0" : "+r"(*s));
    is("pointer", **s, 'b');
    /* pairs: in rdx:rax, from and to variables, memory and constants */
    unsigned __int128 v = ((unsigned __int128)5 << 64) + ~0ul;
    __asm__("addq $1, %%rax; adcq $0, %%rdx" : "+A"(v));
    is("A, high", v >> 64, 6);
    is("A, low", v, 0);
    __asm__("addq $1, %%rax; adcq $1, %%rdx" : "+A"(*w));
    is("*A, high", *w >> 64, 9);
    is("*A, low", *w, 1);
    __asm__("xchgq %%rax, %%rdx" : "=A"(v) : "0"(((unsigned __int128)7 << 64) + 6));
    is("A, constant, high", v >> 64, 6);
    is("A, constant, low", v, 7);
    __asm__("xchgq %%rax, %%rdx" : "=A"(v) : "0"(*w));
    is("A, tied, high", v >> 64, 1);
    long l, m = 3;
    __asm__("shlq $1, %0" : "=A"(l) : "0"(21L));
    is("A, 8 bytes", l, 42);
    __asm__("addq %1, %0" : "+A"(l) : "A"(m), "c"(1));
    is("A, 8 bytes, both", l, 45);
    unsigned long hi, lo;
    __asm__("mulq %3" : "=d"(hi), "=a"(lo) : "1"(1ul << 63), "r"(6ul));
    is("mul", hi * 10 + lo, 30);
}

static long __attribute__((noinline)) named_registers(long a, long b)
{
    register long x __asm__("r8") = a;
    register long y __asm__("rbx") = b;
    register long z __asm__("rcx");
    __asm__("lea (%1,%2), %0" : "=r"(z) : "r"(x), "q"(y));
    __asm__("add $1, %0" : "+qr"(x));
    __asm__("add %1, %0" : "+c"(z) : "r"(x) : "cc", "mem" "ory");
    return z;
}

/* what is clobbered keeps its value: the names in one string or more */
static long __attribute__((noinline)) clobbers(long a, long b, long c)
{
    long d = a * b, e = b * c;
    __asm__ volatile("xor %%ebx, %%ebx; xor %%r12d, %%r12d; mov $1, %%ecx; mov $2, %%esi" : : : "r" "bx", "r12", "ec" "" "x", "si", "cc", "flags", "%xmm3" "", "mm1");
    __asm__ volatile("mov $9, %%r13; mov $9, %%r14; mov $9, %%r15; mov $9, %%edi; mov $9, %%r8d" : : "a"(1) : "r13", "r14", "r15", "edi", "r8");
    return a + b * 10 + c * 100 + d * 1000 + e * 10000;
}

static int __attribute__((noinline)) jumps(int x)
{
    __asm__ goto("test %0, %0; jz %l1; js %l[below]" : : "r"(x) : "cc" : zero, below);
    __asm__ goto("cmp $100, %0; jg %l2; je %l1" : : "r"(x) : : hundred, more);
    return 1;
zero:
    return 0;
below:
    __asm__ goto("cmpl $-100, %0; je %l1; jmp %l2" : : "m"(x) : : hundred, hundred);
    return -1;
hundred:
    return 100;
more:
    return 101;
}

/* more operands than registers are left: the pointers in the frame are read when they are needed */
static int __attribute__((noinline)) many(int *a, int *b, int *c, int *d, int *e, int *f)
{
    int r;
    __asm__("movl %1, %0; addl %2, %0; addl %3, %0; addl %4, %0; addl %5, %0; addl %6, %0"
            : "=&r"(r) : "m"(*a), "m"(*b), "m"(*c), "m"(*d), "m"(*e), "m"(*f));
    __asm__("incl %0; incl %1; incl %2; incl %3" : "+r"(*a), "+r"(*b), "+m"(*c), "+g"(*d) : : "r10", "r11");
    return r * 100 + *a + *b + *c + *d;
}

__asm__(".text\nadd_five: lea 5(%rdi), %rax\nret\n.data\nfive_words: .fill 5, 4, 9\n.text");
long add_five(long);
extern int five_words[5];

int main(void)
{
    letters(0x1234, 1000);
    letters(-2, -1L << 40);
    widths(0x123456789abcdef0);
    int i = 10, n[6] = { 1, 2, 3, 4, 5, 6 };
    struct s8 s = { 1, 2 };
    unsigned __int128 w = (unsigned __int128)8 << 64;
    double d = 8;
    char *t = "abc";
    places(&i, &s, &w, &d, &t);
    is("registers by name", named_registers(20, 300), 341);
    is("clobbers", clobbers(3, 5, 7), 3 + 50 + 700 + 15000 + 350000);
    is("goto", jumps(0) + jumps(5) * 2 + jumps(100) * 3 + jumps(200) * 4, 2 + 300 + 404);
    is("goto below", jumps(-7) + jumps(-100), 200);
    is("many", many(n, n + 1, n + 2, n + 3, n + 4, n + 5), 2114);
    is("asm of the file", add_five(37) + five_words[4], 51);
    printf("%d checks, %d wrong\n", checks, wrong);
    return 0;
}
