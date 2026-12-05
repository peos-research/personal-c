/* ---------------------------------------------- */
/* alloca.S */

#ifdef __leading_underscore
# define _(s) _##s
#else
# define _(s) s
#endif

/* ---------------------------------------------- */
#if defined __x86_64__

.globl _(alloca)
_(alloca):
    pop     %rdx
    mov     %rdi,%rax
    add     $15,%rax
    and     $-16,%rax
    jz      p3

    sub     %rax,%rsp
    mov     %rsp,%rax
p3:
    push    %rdx
    ret

/* ---------------------------------------------- */
#elif defined __aarch64__ || defined __arm64__

.globl _(alloca)
_(alloca):
#ifdef __PECC__
    .int 0x91003c00
    .int 0x927cec00
    .int 0xcb2063ff
    .int 0x910003e0
    .int 0xd65f03c0
#else
    add x0, x0, #15     // Round up to 16-byte boundary
    and x0, x0, #-16    // Ensure 16-byte alignment
    // simple one-time allocation
    sub sp, sp, x0      // Allocate space on stack

p100:
    mov x0, sp          // Return allocated address
    ret                 // Return to caller
#endif

/* ---------------------------------------------- */
#endif
