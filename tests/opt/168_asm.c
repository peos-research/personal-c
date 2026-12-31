/* The assembler: what its directives and expressions put in memory, read by
   C, and inline assembly's constraints, modifiers and operands. */
#include <stdio.h>
#include <stdint.h>
#include <string.h>

static int bad;
#define CHECK(x) do { if (!(x)) bad++, printf("line %d: %s\n", __LINE__, #x); } while (0)

/* expressions, signed as gas's; a comparison is 0 or -1 */
__asm__(
    ".data 0\n"
    ".balign 16\n"
    "a_numbers:\n"
    "  .quad 7 * 6, -7 / 2, -7 % 4, 1 << 40, 0xf0 >> 4\n"
    "  .quad (3 + 4) * 2, 0xff & 0x3c, 0xf0 | 0x0c, 0xff ^ 0x0f, ~0, +5\n"
    "  .quad 3 == 3, 3 != 3, 2 < 3, 3 <= 2, 3 > 2, -1 >= 0, 'A', '\\n'\n"
    "  .quad 0x123456789abcdef0, 1 / -1, 5 % -1\n"
    "a_numbers_end:\n"
    "a_sizes:\n"
    "  .byte 1, 2, 255\n"
    "  .byte 4; .short 0x1234, -2; .word 5\n"
    "  .int 0x12345678; .long -3\n"
    "  .balign 8\n"
    "a_pointers:\n"
    "  .quad a_numbers, a_numbers + 8, a_numbers_end - a_numbers, a_pointers - .\n"
    "a_strings:\n"
    "  .ascii \"ab\", \"cd\"\n"
    "  .asciz \"ef\"\n"
    "  .string \"g\\th\", \"\"\n"
    "a_fill:\n"
    "  .fill 3, 2, 0x4142\n"
    "  .fill 2\n"
    "  .fill 1, 9, 0x01020304\n"
    "  .skip 2, 0x55\n"
    "  .space 1\n"
    "  .rept 3\n  .byte 9\n  .rept 2; .byte 8; .endr\n  .endr\n"
    "a_org:\n"
    "  .byte 1\n"
    "  .org a_org + 8\n"
    "  .byte 2\n"
    "  .p2align 4, 0x77\n"
    "a_after:\n"
    "  .byte 3\n"
    "  .set a_value, 11\n"
    "a_other = a_value * 2\n"
    "  .int a_value, a_other\n"
    "  .set a_value, 12\n"
    "  .int a_value\n"
    "1: .int 1f - 1b\n"
    "1: .int . - 1b\n"
    "  .size a_after, . - a_after\n"
    "  .type a_after, @object\n"
    "  .type a_nothing, \"function\"\n"
    "  .ident \"a test\"\n"
    "  .file \"168_asm.c\"\n"
    "# a comment 'of any kind'\n"
    "  .bss\n"
    "  .balign 8\n"
    "a_zeros: .skip 16; .quad 0\n"
    "a_zeros_end:\n"
    "  .section .rodata.a_mine, \"a\", @progbits\n"
    "a_constant: .int 77\n"
    "  .previous\n"
    "  .int 0\n"
    "  .data\n"
    "  .int 5\n"
    "  .text 0\n"
    "  .pushsection .data.a_pushed, \"aw\"\n"
    "a_pushed: .int 78\n"
    "  .popsection\n"
    "  .code64\n"
    "a_add: lea (%rdi,%rsi), %rax\n"
    "  .align 8\n"
    "  ret\n"
    "  .globl a_add_seen\n"
    "  .hidden a_add_seen\n"
    "a_add_seen = a_add\n");

extern const int64_t a_numbers[], a_numbers_end[];
extern const unsigned char a_sizes[], a_strings[], a_fill[], a_org[], a_after[];
extern const uint64_t a_pointers[];
extern uint64_t a_zeros[], a_zeros_end[];
extern const int a_constant, a_pushed;
long a_add_seen(long a, long b);

static void data(void)
{
    static const int64_t numbers[] = { 42, -3, -3, 1ll << 40, 15, 14, 0x3c, 0xfc, 0xf0, -1, 5,
        -1, 0, -1, 0, -1, 0, 'A', '\n', 0x123456789abcdef0, -1, 0 };
    static const unsigned char sizes[] = { 1, 2, 255, 4, 0x34, 0x12, 0xfe, 0xff, 5, 0,
        0x78, 0x56, 0x34, 0x12, 0xfd, 0xff, 0xff, 0xff };
    static const unsigned char filled[] = { 0x42, 0x41, 0x42, 0x41, 0x42, 0x41, 0, 0, 4, 3, 2, 1, 0, 0, 0, 0,
        0x55, 0x55, 0, 9, 8, 8, 9, 8, 8, 9, 8, 8 };
    static const unsigned char after[] = { 3, 11, 0, 0, 0, 22, 0, 0, 0, 12, 0, 0, 0, 4, 0, 0, 0, 0, 0, 0, 0 };
    int i;
    CHECK(a_numbers_end - a_numbers == sizeof numbers / 8);
    for (i = 0; i < (int)(sizeof numbers / 8); i++)
        if (a_numbers[i] != numbers[i])
            bad++, printf("number %d is %llx\n", i, (long long)a_numbers[i]);
    CHECK(!memcmp(a_sizes, sizes, sizeof sizes));
    CHECK(((uintptr_t)a_pointers & 7) == 0);
    CHECK(a_pointers[0] == (uintptr_t)a_numbers && a_pointers[1] == (uintptr_t)a_numbers + 8);
    CHECK(a_pointers[2] == sizeof numbers && a_pointers[3] == (uint64_t)-24);
    CHECK(!memcmp(a_strings, "abcdef\0g\th\0\0", 12) && a_fill == a_strings + 12);
    CHECK(!memcmp(a_fill, filled, sizeof filled) && a_org == a_fill + sizeof filled);
    CHECK(a_org[0] == 1 && a_org[7] == 0 && a_org[8] == 2 && a_after[-1] == 0x77);
    CHECK(!memcmp(a_after, after, sizeof after) && ((uintptr_t)a_after & 15) == 0);
    CHECK(!memcmp(a_after + sizeof after, "\5\0\0", 4));
    CHECK(a_zeros_end - a_zeros == 3 && !a_zeros[0] && !a_zeros[2]);
    CHECK(a_constant == 77 && a_pushed == 78 && a_add_seen(40, 2) == 42);
}

typedef unsigned __int128 u128;
struct one { signed char v; };
struct two { short v; };
struct eight { int a, b; };

/* more than the four registers with old byte names are taken: the bytes in
   rsi, rdi, r8 ... under their own names */
static __attribute__((noinline)) int high_bytes(char a, char b, char c, char d, char e, char f, char g)
{
    char out[8] = { 1, 1, 1, 1, 1, 1, 1, 1 };
    __asm__("mov %1, (%0)\n mov %2, 1(%0)\n mov %3, 2(%0)\n mov %4, 3(%0)\n"
            "mov %5, 4(%0)\n mov %6, 5(%0)\n mov %b7, 6(%0)"
            : : "r"(out), "r"(a), "r"(b), "r"(c), "r"(d), "r"(e), "r"(f), "r"(g) : "memory");
    return !memcmp(out, "abcdefg\1", 8);
}

static void through_pointer(u128 *p, unsigned long long *q, double *d, struct eight *e)
{
    unsigned long long twice;
    __asm__("add $1, %%rax\n adc $0, %%rdx" : "+A"(*p) : : "cc");
    __asm__("mov $9, %0" : "=A"(*q));
    __asm__("btr $63, %0" : "+r"(*d) : : "cc");
    __asm__("rol $32, %0" : "+r"(*e) : : "cc");
    __asm__("lea (%2,%2), %0" : "=r"(twice) : "0"(1ull), "r"(*q));
    CHECK(twice == 18);
}

static void operands(void)
{
    /* the pair, and what is no pair */
    unsigned long long guard[3] = { 5, 6, 7 }, x = 3, y;
    u128 wide = (u128)1 << 64 | 0xffffffffffffffffull, product;
    double d = -2.5;
    float f = 1.5f;
    struct one one = { -5 };
    struct two two = { -500 };
    struct eight eight = { 1, 2 };
    void *address;
    int i, j = 5;
    char hi;

    __asm__("mov $1, %0" : "=A"(guard[1]));
    CHECK(guard[0] == 5 && guard[1] == 1 && guard[2] == 7);
    __asm__("add $1, %0" : "=A"(y) : "0"(x) : "cc");
    CHECK(y == 4);
    __asm__("mulq %2" : "=A"(product) : "a"(~0ull), "r"(~0ull) : "cc");
    CHECK(product == (u128)~0ull * ~0ull);
    __asm__("add $1, %%rax\n adc $0, %%rdx" : "=A"(product) : "0"(wide) : "cc");
    CHECK(product == (u128)2 << 64);
    __asm__("mov %%rdx, %0" : "=r"(x) : "A"((u128)7 << 64 | 3));
    CHECK(x == 7);
    through_pointer(&wide, &guard[1], &d, &eight);
    CHECK(wide == (u128)2 << 64 && guard[0] == 5 && guard[1] == 9 && guard[2] == 7);
    CHECK(d == 2.5 && eight.a == 2 && eight.b == 1);

    /* constants */
    __asm__("mov %1, %0" : "=r"(x) : "i"(0x123456789abcdef0ull));
    CHECK(x == 0x123456789abcdef0ull);
    __asm__("mov %1, %0" : "=r"(x) : "i"(-2));
    CHECK(x == -2ull);
    __asm__("mov $%c1, %0\n sub $%n2, %0" : "=r"(x) : "n"(40), "n"(2) : "cc");
    CHECK(x == 42);
    __asm__("lea %P1(%2), %0" : "=r"(x) : "i"(8), "r"(guard));
    CHECK(x == (uintptr_t)(guard + 1));
    __asm__("lea %P1(%%rip), %0" : "=r"(x) : "i"(&a_numbers[2]));
    CHECK(x == (uintptr_t)&a_numbers[2]);
    __asm__("lea %1, %0" : "=r"(address) : "m"(*(int *)0x12345678));
    CHECK(address == (void *)0x12345678);
    __asm__("mov %1, %0" : "=r"(x) : "m"(a_numbers[3]));
    CHECK(x == 1ull << 40);

    /* the bits of a float, a double and small structs */
    __asm__("mov %1, %0" : "=r"(i) : "r"(f));
    CHECK(i == 0x3fc00000);
    __asm__("mov %1, %0" : "=r"(x) : "r"(d));
    CHECK(x == 0x4004000000000000ull);
    __asm__("mov %1, %0" : "=r"(d) : "r"(0xbff0000000000000ull));
    CHECK(d == -1.0);
    __asm__("movsbl %1, %0" : "=r"(i) : "q"(one));
    CHECK(i == -5);
    __asm__("movswl %1, %0" : "=r"(i) : "r"(two));
    CHECK(i == -500);
    __asm__("mov %1, %0" : "=r"(x) : "r"(eight));
    CHECK(x == (1ull << 32 | 2));

    /* modifiers */
    __asm__("mov $0x12345678, %k0\n mov %h0, %b1\n mov %w0, %w2" : "=&Q"(i), "=&q"(hi), "=r"(x) : : "cc");
    CHECK(i == 0x12345678 && hi == 0x56 && (x & 0xffff) == 0x5678);
    __asm__("xor %k0, %k0\n mov %q1, %q0" : "=&r"(x) : "r"(guard) : "cc");
    CHECK(x == (uintptr_t)guard);
    __asm__("mov %[from], %[to]" : [to] "=r"(i) : [from] "r"(j));
    CHECK(i == 5);
    /* every register by its name, and clobbered ones kept */
    __asm__("lea (%%rsi,%%rdi), %0\n add %%rbx, %0\n add %%rcx, %0\n xor %%r12d, %%r12d"
            : "=a"(x) : "S"(1ull), "D"(2ull), "b"(4ull), "c"(8ull) : "r12", "r13", "memory", "cc");
    CHECK(x == 15);
    __asm__("xor %%ebx, %%ebx\n xor %%esi, %%esi\n mov %1, %0" : "=r"(x) : "r"(16ull) : "ebx", "si", "rdi", "xmm3", "cc");
    CHECK(x == 16);
    CHECK(high_bytes('a', 'b', 'c', 'd', 'e', 'f', 'g'));
}

static int jumps(int k)
{
    __asm__ goto("cmp $3, %0\n je %l1\n jg %l[more]" : : "r"(k) : "cc" : three, more);
    return 1;
three:
    return 3;
more:
    return 4;
}

int main(void)
{
    data();
    operands();
    CHECK(jumps(2) == 1 && jumps(3) == 3 && jumps(9) == 4);
    printf(bad ? "%d wrong\n" : "all right\n", bad);
    return 0;
}
