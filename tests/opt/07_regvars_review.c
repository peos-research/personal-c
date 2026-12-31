/* OPTI_REGVARS, the review's cases (TO.7.1 item 2): a function that
   returns twice known only by returns_twice (on the second declaration
   of a prototype, or on the first); the body read twice from the same
   tokens (a self-referential macro and a macro defined in the body after
   a use are not expanded again; __COUNTER__, __LINE__); static locals
   that point at static locals; a table of label addresses; values of
   char, short and bool locals in registers across calls. The expected
   output is gcc's (-O0). */
#include <stdio.h>
#include <setjmp.h>

static unsigned long hash = 5381;
static void mix(unsigned long v) { hash = hash * 33 + v; }

#if defined __x86_64__
/* setjmp and longjmp under other names (as libc's: rbx rbp r12-r15 rsp rip, and the
   shadow stack's pointer, in bytes: rdsspq, incsspq): only the attribute says they return twice */
__asm__(".text\n"
        "guard_set1:\n"
        "guard_set2:\n"
        "    mov %rbx, 0(%rdi)\n"
        "    mov %rbp, 8(%rdi)\n"
        "    mov %r12, 16(%rdi)\n"
        "    mov %r13, 24(%rdi)\n"
        "    mov %r14, 32(%rdi)\n"
        "    mov %r15, 40(%rdi)\n"
        "    lea 8(%rsp), %rdx\n"
        "    mov %rdx, 48(%rdi)\n"
        "    mov (%rsp), %rdx\n"
        "    mov %rdx, 56(%rdi)\n"
        "    xor %eax, %eax\n    .byte 0xf3, 0x48, 0x0f, 0x1e, 0xc8\n    mov %rax, 64(%rdi)\n"
        "    xor %eax, %eax\n    ret\n"
        "guard_jump:\n"
        "    xor %ecx, %ecx\n    .byte 0xf3, 0x48, 0x0f, 0x1e, 0xc9\n    mov 64(%rdi), %rdx\n    test %rcx, %rcx\n    jz 1f\n"
        "    sub %rcx, %rdx\n    shr $3, %rdx\n    inc %rdx\n    .byte 0xf3, 0x48, 0x0f, 0xae, 0xea\n1:  mov %esi, %eax\n"
        "    mov 0(%rdi), %rbx\n"
        "    mov 8(%rdi), %rbp\n"
        "    mov 16(%rdi), %r12\n"
        "    mov 24(%rdi), %r13\n"
        "    mov 32(%rdi), %r14\n"
        "    mov 40(%rdi), %r15\n"
        "    mov 48(%rdi), %rsp\n"
        "    jmp *56(%rdi)\n");
typedef long guard_t[9];
int guard_set1(long *g); int guard_set1(long *g) __attribute__((returns_twice));
int guard_set2(long *g) __attribute__((returns_twice));
int guard_set2(long *g);
void guard_jump(long *g, int v) __attribute__((noreturn));
#define SET1(g) guard_set1(g)
#define SET2(g) guard_set2(g)
#define JUMP(g, v) guard_jump(g, v)
#else
typedef jmp_buf guard_t;
#define SET1(g) setjmp(g)
#define SET2(g) setjmp(g)
#define JUMP(g, v) longjmp(g, v)
#endif

static guard_t guard;
static void thrower(int i) { if (i == 3) JUMP(guard, 7); }

/* locals changed after the first return, read after the second (in
   memory, as gcc -O0 keeps them, when the function returns twice) */
#define TWICE(name, SET) \
static int name(int n) \
{ \
    int a = 0, b = 100, c = 5, i, r; \
    r = SET(guard); \
    if (r) \
        return a * 1000 + b + c + r; \
    for (i = 0; i < n; i++) { \
        a += i; \
        b -= 2; \
        c ^= a; \
        thrower(i); \
    } \
    return a + b + c; \
}
TWICE(twice1, SET1)
TWICE(twice2, SET2)

/* the body is preprocessed once: what pass 2 reads is what pass 1 read */
static int twice(int x) { return x * 2; }
#define twice(x) twice((x) + 1)

static int macros(int n)
{
    int y = n, i, Z = 1, c0 = __COUNTER__, c1 = __COUNTER__;
    for (i = 0; i < 3; i++)
        y += twice(y);
    y += Z;
#define Z 100
    y += Z + c0 * 10 + c1 + __LINE__;
    return y;
}
#undef Z

/* static locals pointing at static locals, a string, a table of label
   addresses */
static int statics(int n)
{
    static int a = 5;
    static int *pa = &a;
    static const char *msg = "static";
    static int arr[] = { 1, 2, 3 };
    static int *pc = &arr[1];
    static void *tab[] = { &&l0, &&l1, &&l2 };
    int s = 0, i;
    for (i = 0; i < n; i++) {
        s += *pa + arr[i % 3] + pc[i & 1] + msg[i % 6];
        goto *tab[i % 3];
    l0: s += 1; continue;
    l1: s += 10; continue;
    l2: s += 100; continue;
    }
    a++;
    return s;
}

/* narrow locals in registers, across calls: wrapped by stores, extended
   by loads */
static int narrow(int n)
{
    signed char c = 120;
    unsigned char uc = 250;
    short s = 32760;
    unsigned short us = 65530;
    _Bool b = 0;
    int i;
    for (i = 0; i < n; i++) {
        c++;
        uc += 3;
        s += 5;
        us++;
        b = !b;
        mix(c), mix(uc), mix(s), mix(us), mix(b);
        mix(c * uc), mix(s >> 1), mix(us >> 3), mix(-c), mix(~uc);
        mix((c < 0) + (uc > 200) * 2 + (s < 0) * 4);
    }
    return c + uc + s + us + b;
}

int main(void)
{
    int r1 = twice1(5), r2 = twice2(5), m = macros(3), s1 = statics(7);
    int s2 = statics(4);
    printf("twice %d %d\n", r1, r2);
    printf("macros %d statics %d %d\n", m, s1, s2);
    mix(narrow(300));
    printf("narrow %lu\n", hash);
    return 0;
}
