/* PECC: the shared header */
#ifndef _PECC_H
#define _PECC_H

#define _GNU_SOURCE
#include "config.h"

#include <stdarg.h>
#include <stdlib.h>
#include <stdio.h>
/* gnu headers use to #define __attribute__ to empty for non-gcc compilers */
#ifdef __PECC__
# undef __attribute__
#endif
#include <string.h>
#include <errno.h>
#include <math.h>
#include <setjmp.h>
#include <time.h>

/* Files are C's (FILE). What C has not: the current directory, a path made
   absolute, an output file's mode. CONFIG_PECC_POSIX 1 (the default, a host
   build): POSIX's getcwd, realpath, open; 0 (a system without POSIX:
   its C library's own file functions). */
#ifndef CONFIG_PECC_POSIX
# define CONFIG_PECC_POSIX 1
#endif
#if CONFIG_PECC_POSIX
# include <fcntl.h>
# include <unistd.h>
# include <sys/time.h>
#else
# include <file.h>
#endif
/* XXX: need to define this to use them in non ISOC99 context */
extern float strtof (const char *__nptr, char **__endptr);
extern long double strtold (const char *__nptr, char **__endptr);

#ifndef O_BINARY
# define O_BINARY 0
#endif

#ifndef offsetof
#ifdef __clang__ // clang -fsanitize compains about: NULL+value
#define offsetof(type, field) __builtin_offsetof(type, field)
#else
#define offsetof(type, field) ((size_t) &((type *)0)->field)
#endif
#endif

#ifndef countof
#define countof(tab) (sizeof(tab) / sizeof((tab)[0]))
#endif

# define NORETURN __attribute__((noreturn))
# define ALIGNED(x) __attribute__((aligned(x)))
# define PRINTF_LIKE(x,y) __attribute__ ((format (printf, (x), (y))))

# define IS_DIRSEP(c) (c == '/')
# define IS_ABSPATH(p) IS_DIRSEP(p[0])
# define PATHCMP strcmp
# define PATHSEP ":"

/* -------------------------------------------- */

/* parser debug */
/* #define PARSE_DEBUG */
/* preprocessor debug */
/* #define PP_DEBUG */
/* include file debug */
/* #define INC_DEBUG */
/* memory leak debug (only for single threaded usage) */
/* #define MEM_DEBUG 1,2,3 */
/* assembler debug */
/* #define ASM_DEBUG */

/* target selection */
/* #define PECC_TARGET_X86_64 *//* x86-64 code generator */
/* #define PECC_TARGET_ARM64  *//* ARMv8 code generator */

/* default target is the host */
#if !defined PECC_TARGET_X86_64 && !defined PECC_TARGET_ARM64
# if defined __x86_64__
#  define PECC_TARGET_X86_64
# elif defined __aarch64__
#  define PECC_TARGET_ARM64
# else
#  error "no target: pecc generates code for x86_64 and arm64 only"
# endif
#endif

#define TARGETOS_Linux 1 /* for peccdefs_.h */

# define PECC_TARGET_UNIX 1

#ifdef CONFIG_PECC_PIE
# define CONFIG_PECC_PIC 1
#endif

/* ------------ path configuration ------------ */

#ifndef CONFIG_SYSROOT
# define CONFIG_SYSROOT ""
#endif

#if !defined CONFIG_PECCDIR
# define CONFIG_PECCDIR "/usr/local/lib/pecc"
#endif

#ifdef CONFIG_TRIPLET
# define USE_TRIPLET(s) s "/" CONFIG_TRIPLET
# define ALSO_TRIPLET(s) USE_TRIPLET(s) PATHSEP s
#else
# define USE_TRIPLET(s) s
# define ALSO_TRIPLET(s) s
#endif

/* path to find crt1.o, crti.o and crtn.o */
#ifndef CONFIG_PECC_CRTPREFIX
# define CONFIG_PECC_CRTPREFIX \
    USE_TRIPLET(CONFIG_SYSROOT "/usr/lib")
#endif

/* Below: {B} is substituted by CONFIG_PECCDIR (rsp. -B option) */

/* system include paths */
#ifndef CONFIG_PECC_SYSINCLUDEPATHS
#  define CONFIG_PECC_SYSINCLUDEPATHS \
    "{B}/include" PATHSEP ALSO_TRIPLET(CONFIG_SYSROOT "/usr/include")
#endif

/* library search paths */
#ifndef CONFIG_PECC_LIBPATHS
#  define CONFIG_PECC_LIBPATHS \
    "{B}" PATHSEP ALSO_TRIPLET(CONFIG_SYSROOT "/usr/lib")
#endif

/* name of ELF interpreter */
#ifndef CONFIG_PECC_ELFINTERP
# if   defined PECC_TARGET_ARM64
#  define CONFIG_PECC_ELFINTERP "/lib/ld-linux-aarch64.so.1"
# elif defined(PECC_TARGET_X86_64)
#  define CONFIG_PECC_ELFINTERP "/lib64/ld-linux-x86-64.so.2"
# else
#  define CONFIG_PECC_ELFINTERP "/lib/ld-linux.so.2"
# endif
#endif

/* (target specific) libpecc1.a */
#ifndef PECC_LIBPECC1
# define PECC_LIBPECC1 "libpecc1.a"
#endif

/* <cross-prefix-to->libpecc1.a */
#ifndef CONFIG_PECC_CROSSPREFIX
# define CONFIG_PECC_CROSSPREFIX ""
#endif

/* -------------------------------------------- */

#include "libpecc.h"
#include "elf.h"
#include "dwarf.h"

/* -------------------------------------------- */

#ifndef PUB_FUNC /* functions used by pecc.c but not in libpecc.h */
# define PUB_FUNC
#endif

#ifndef ONE_SOURCE
# define ONE_SOURCE 0
#endif

#if ONE_SOURCE
#define ST_INLN static inline
#define ST_FUNC static
#define ST_DATA static
#else
#define ST_INLN
#define ST_FUNC
#define ST_DATA extern
#endif

#ifdef PECC_PROFILE /* profile all functions */
# define static
# define inline
#endif

/* -------------------------------------------- */
/* include the target specific definitions */

#define TARGET_DEFS_ONLY
#if defined PECC_TARGET_X86_64
# include "x86_64-gen.c"
# include "x86_64-link.c"
#elif defined PECC_TARGET_ARM64
# include "arm64-gen.c"
# include "arm64-link.c"
# include "arm64-asm.c"
#else
#error unknown target
#endif
#undef TARGET_DEFS_ONLY

/* -------------------------------------------- */

#if PTR_SIZE == 8
# define ELFCLASSW ELFCLASS64
# define ElfW(type) Elf##64##_##type
# define ELFW(type) ELF##64##_##type
# define ElfW_Rel ElfW(Rela)
# define SHT_RELX SHT_RELA
# define REL_SECTION_FMT ".rela%s"
#else
# define ELFCLASSW ELFCLASS32
# define ElfW(type) Elf##32##_##type
# define ELFW(type) ELF##32##_##type
# define ElfW_Rel ElfW(Rel)
# define SHT_RELX SHT_REL
# define REL_SECTION_FMT ".rel%s"
#endif
/* target address type */
#define addr_t ElfW(Addr)
#define ElfSym ElfW(Sym)

#if PTR_SIZE == 8
# define LONG_SIZE 8
#else
# define LONG_SIZE 4
#endif

/* -------------------------------------------- */

#define INCLUDE_STACK_SIZE  200 /* #include nesting, as gcc's limit */
#define IFDEF_STACK_INIT    64 /* #if nesting held in the state; it grows */
#define VSTACK_INIT         512 /* the value stack's first size; it grows */
#define STRING_MAX_SIZE     1024
#define TOKSTR_MAX_SIZE     256
#define PACK_STACK_SIZE     8

#define TOK_HASH_SIZE       16384 /* must be a power of two */
#define TOK_ALLOC_INCR      512  /* must be a power of two */
#define TOK_MAX_SIZE        4 /* token max size in int unit when stored in string */

/* token symbol management */
typedef struct TokenSym {
    struct TokenSym *hash_next;
    struct Sym *sym_define; /* direct pointer to define */
    struct Sym *sym_label; /* direct pointer to label */
    struct Sym *sym_struct; /* direct pointer to structure */
    struct Sym *sym_identifier; /* direct pointer to identifier */
    int tok; /* token number */
    int len;
    char str[1];
} TokenSym;

typedef int nwchar_t;

typedef struct CString {
    int size; /* size in bytes */
    int size_allocated;
    char *data; /* nwchar_t* in cases */
} CString;

/* type definition */
typedef struct CType {
    int t;
    struct Sym *ref;
} CType;

/* long double words on host(!) platform */
#define LDOUBLE_WORDS ((sizeof(long double)+3)/4)

/* constant value */
typedef union CValue {
    long double ld;
    double d;
    float f;
    uint64_t i;
    struct {
        char *data;
        int size;
    } str;
    int tab[LDOUBLE_WORDS];
} CValue;

/* value on stack */
typedef struct SValue {
    CType type;      /* type */
    unsigned short r;      /* register + flags */
    unsigned short r2;     /* second register, used for 'long long'
                              type. If not used, set to VT_CONST */
    union {
      struct { int jtrue, jfalse; }; /* forward jmps */
      CValue c;         /* constant, if VT_CONST */
    };
    union {
      struct { unsigned short cmp_op, cmp_r; }; /* VT_CMP operation */
      struct Sym *sym;  /* symbol, if (VT_SYM | VT_CONST), or if */
    };                  /* result of unary() for an identifier. */
    /* OPTI_IR: an lvalue of a struct's member (unary()): the object it
       lies in is [address - obj_off, address - obj_off + obj_size); held
       while r, r2 and c are what they were then (obj_r, obj_r2, obj_c);
       obj_size 0: none (ir_obj_load) */
    int obj_off, obj_size;
    unsigned short obj_r, obj_r2;
    int64_t obj_c;
    /* OPTI_IR: a local object's own address while c is lstart_c, the
       object's first byte (unary(): ir_lstart_note); 0: none */
    unsigned char lstart;
    int lstart_c;
    /* OPTI_IRHINT: __builtin_expect's value for this one: 1 true, 2
       false, 0 none (gvtst notes its jump's likely way, ir_hint_note) */
    unsigned char expect;
} SValue;

/* symbol attributes */
struct SymAttr {
    unsigned short
    aligned     : 5, /* alignment as log2+1 (0 == unspecified) */
    packed      : 1,
    weak        : 1,
    visibility  : 2,
    dllexport   : 1,
    nodecorate  : 1,
    dllimport   : 1,
    addrtaken   : 1,
    nodebug     : 1,
    constexpr_  : 1, /* C23 constexpr object */
    xxxx        : 1; /* not used */
};

/* function attributes or temporary attributes for parsing */
/* a set of instruction set extensions, ISA_* (peccvec.c) */
typedef unsigned long long vec_isa_t;

struct FuncAttr {
    unsigned
    func_call   : 3, /* calling convention (0..5), see below */
    func_type   : 2, /* FUNC_OLD/NEW/ELLIPSIS */
    func_noreturn : 1, /* attribute((noreturn)) */
    func_ctor   : 1, /* attribute((constructor)) */
    func_dtor   : 1, /* attribute((destructor)) */
    func_alwinl : 1, /* always_inline */
    func_rtwice : 1, /* attribute((returns_twice)) (pecc, OPTI_REGVARS) */
    func_nossp  : 1, /* attribute((no_stack_protector)) (pecc, -fstack-protector) */
    func_ssp    : 1, /* attribute((stack_protect)) (pecc) */
    func_noinl  : 1, /* attribute((noinline)), noclone, noipa (pecc, OPTI_INLINE) */
    func_used   : 1; /* attribute((used)): a static inline one emitted unused too (pecc) */
    vec_isa_t func_isa; /* attribute((target("..."))): ISA_* (pecc, peccvec.c) */
};

/* symbol management */
typedef struct Sym {
    int v; /* symbol token */
    unsigned short r; /* associated register or VT_CONST/VT_LOCAL and LVAL type */
    struct SymAttr a; /* symbol attributes */
    union {
        struct {
            int c; /* associated number or Elf symbol index */
            union {
                int sym_scope; /* scope level for locals */
                int jnext; /* next jump label */
                int jind; /* label position */
                struct FuncAttr f; /* function attributes */
                int auxtype; /* bitfield access type */
            };
        };
        long long enum_val; /* enum constant if IS_ENUM_VAL */
        int *d; /* define token stream */
        struct Sym *cleanup_func;
    };

    CType type; /* associated type */
    union {
        struct Sym *next; /* next related symbol (for fields and anoms) */
        int *e; /* expanded token stream with preprocessor macros */
        int asm_label; /* associated asm label */
        struct Sym *cleanupstate; /* in defined labels */
        int *vla_array_str; /* vla array code */
    };
    struct Sym *prev; /* prev symbol in stack */
    union {
        struct Sym *prev_tok; /* previous symbol for this token */
        struct Sym *cleanup_sym; /* symbol from __attribute__((cleanup())) */
        struct Sym *cleanup_label; /* label in 'pending_gotos' chain */
    };
} Sym;

/* section definition */
typedef struct Section {
    unsigned long data_offset; /* current data offset */
    unsigned char *data;       /* section data */
    unsigned long data_allocated; /* used for realloc() handling */
    PECCState *s1;
    int sh_name;             /* elf section name (only used during output) */
    int sh_num;              /* elf section number */
    int sh_type;             /* elf section type */
    int sh_flags;            /* elf section flags */
    int sh_info;             /* elf section info */
    int sh_addralign;        /* elf section alignment */
    int sh_entsize;          /* elf entry size */
    unsigned long sh_size;   /* section size (only used during output) */
    addr_t sh_addr;          /* address at which the section is relocated */
    unsigned long sh_offset; /* file offset */
    int nb_hashed_syms;      /* used to resize the hash table */
    struct Section *link;    /* link to another section */
    struct Section *reloc;   /* corresponding section for relocation, if any */
    struct Section *hash;    /* hash table for symbols */
    struct Section *prev;    /* previous section on section stack */
    char name[1];           /* section name */
} Section;

typedef struct DLLReference {
    int level;
    void *handle;
    unsigned char found, index;
    char name[1];
} DLLReference;

/* -------------------------------------------------- */

#define SYM_STRUCT     0x40000000 /* struct/union/enum symbol space */
#define SYM_FIELD      0x20000000 /* struct/union field symbol space */
#define SYM_FIRST_ANOM 0x10000000 /* first anonymous sym */

/* stored in 'Sym->f.func_type' field */
#define FUNC_NEW       1 /* ansi function prototype */
#define FUNC_OLD       2 /* old function prototype */
#define FUNC_ELLIPSIS  3 /* ansi function prototype with ... */

/* stored in 'Sym->f.func_call' field */
#define FUNC_CDECL     0 /* standard c call */
#define FUNC_STDCALL   1 /* pascal c call */
#define FUNC_FASTCALL1 2 /* first param in %eax */
#define FUNC_FASTCALL2 3 /* first parameters in %eax, %edx */
#define FUNC_FASTCALL3 4 /* first parameter in %eax, %edx, %ecx */
#define FUNC_FASTCALLW 5 /* first parameter in %ecx, %edx */
#define FUNC_THISCALL  6 /* first param in %ecx */
#define FUNC_PRESERVE_NONE 7 /* pecc: clang's preserve_none (x86_64): integer
                              arguments in r12-r15, rdi, rsi, rdx, rcx, r8, r9, r11,
                              rax; no register kept but rsp and rbp */

/* field 'Sym.t' for macros */
#define MACRO_OBJ      0 /* object like macro */
#define MACRO_FUNC     1 /* function like macro */
#define MACRO_JOIN     2 /* macro uses ## */

/* field 'Sym.r' for C labels */
#define LABEL_DEFINED  0 /* label is defined */
#define LABEL_FORWARD  1 /* label is forward defined */
#define LABEL_DECLARED 2 /* label is declared but never used */
#define LABEL_GONE     3 /* label isn't in scope, but not yet popped
                            from local_label_stack (stmt exprs) */

/* type_decl() types */
#define TYPE_ABSTRACT  1 /* type without variable */
#define TYPE_DIRECT    2 /* type with variable */
#define TYPE_PARAM     4 /* type declares function parameter */
#define TYPE_NEST      8 /* nested call to post_type */

#define IO_BUF_SIZE 8192

typedef struct BufferedFile {
    uint8_t *buf_ptr;
    uint8_t *buf_end;
    FILE *fp;        /* what is not in the buffer yet; NULL: all is */
    int whole;       /* a file read whole when it was opened (pecc_open) */
    struct BufferedFile *prev;
    int line_num;    /* current line number - here to simplify code */
    int line_ref;    /* pecc -E: last printed line; 0: write a marker first */
    int ifndef_macro;  /* #ifndef macro / #endif search */
    int ifndef_macro_saved; /* saved ifndef_macro */
    int ifdef_depth; /* #if nesting at the start of the file */
    int include_next_index; /* next search path */
    int prev_tok_flags; /* saved tok_flags */
    char filename[1024];    /* filename */
    char *true_filename; /* filename not modified by # line directive */
    unsigned char unget[4];
    unsigned char buffer[1]; /* extra size for CH_EOB char */
} BufferedFile;

#define CH_EOB   '\\'       /* end of buffer or '\0' char in file */
#define CH_EOF   (-1)   /* end of file */

/* used to record tokens */
typedef struct TokenString {
    int *str;
    int len;
    int need_spc;
    int allocated_len;
    int last_line_num;
    int save_line_num;
    /* used to chain token-strings with begin/end_macro() */
    struct TokenString *prev;
    const int *prev_ptr;
    char alloc;
} TokenString;

/* GNUC attribute definition */
typedef struct AttributeDef {
    struct SymAttr a;
    struct FuncAttr f;
    struct Section *section;
    Sym *cleanup_func;
    int alias_target; /* token */
    int asm_label; /* associated asm label */
    char attr_mode; /* __attribute__((__mode__(...))) */
    char auto_type; /* C23 auto without a type: the initializer's */
    char new_section; /* section is new */
    unsigned short vector_size; /* __attribute__((vector_size(N))) (peccvec.c) */
    unsigned char clones; /* target_clones: how many (peccvec.c) */
    vec_isa_t clone_isa[8]; /* their ISA_* (0: "default") */
    unsigned int ctor_prio, dtor_prio; /* constructor(N), destructor(N): N + 1, 0 none (pecc) */
} AttributeDef;

/* inline functions */
typedef struct InlineFunc {
    TokenString *func_str;
    Sym *sym;
    char filename[1];
} InlineFunc;

/* include file cache, used to find files faster and also to eliminate
   inclusion if the include file is protected by #ifndef ... #endif */
typedef struct CachedInclude {
    int ifndef_macro;
    int once;
    int hash_next; /* -1 if none */
    char filename[1]; /* path specified in #include */
} CachedInclude;

#define CACHED_INCLUDES_HASH_SIZE 32

#ifdef CONFIG_PECC_ASM
typedef struct ExprValue {
    uint64_t v;
    Sym *sym;
    int pcrel;
} ExprValue;

#define MAX_ASM_OPERANDS 30
typedef struct ASMOperand {
    int id; /* GCC 3 optional identifier (0 if number only supported) */
    char constraint[16];
    char asm_str[16]; /* computed asm string for operand */
    SValue *vt; /* C value of the expression */
    int vdepth; /* its place on the value stack (vt moves with the stack) */
    int ref_index; /* if >= 0, gives reference to a output constraint */
    int input_index; /* if >= 0, gives reference to an input constraint */
    int priority; /* priority, used to assign registers */
    int reg; /* if >= 0, register number used for this operand */
    int is_llong; /* true if double register value */
    int is_memory; /* true if memory operand */
    int is_rw;     /* for '+' modifier */
    int is_label;  /* for asm goto */
} ASMOperand;
#endif

/* extra symbol attributes (not in symbol table) */
struct sym_attr {
    unsigned got_offset;
    unsigned plt_offset;
    int plt_sym;
    int dyn_index;
    unsigned char linker_sym:1;
};

struct PECCState {
    unsigned char verbose; /* if true, display some information during compilation */
    unsigned char nostdinc; /* if true, no standard headers are added */
    unsigned char nostdlib; /* if true, no standard libraries are added */
    unsigned char nostdlib_paths; /* if true, the default paths are not searched for libraries */
    unsigned char nocommon; /* if true, do not use common symbols for .bss data */
    unsigned char static_link; /* if true, static linking is performed */
    unsigned char rdynamic; /* if true, all symbols are exported */
    unsigned char symbolic; /* if true, resolve symbols in the current module first */
    unsigned char znodelete; /* Set DF_1_NODELETE in dynamic section */
    unsigned short filetype; /* file type for compilation (NONE,C,ASM,PC) */
    unsigned char optimize; /* -O<n>: __OPTIMIZE__ for n > 0, and with n > 0 the optimizations
                               in -O1 (peccopt.c); -O0 generates exactly upstream's code */
    unsigned char option_pthread; /* -pthread option */
    unsigned char enable_new_dtags; /* -Wl,--enable-new-dtags */
    unsigned int  cversion; /* supported C ISO version, 199901 (the default), 201112, 201710, 202311 */

    /* C language options */
    unsigned char char_is_unsigned;
    unsigned char leading_underscore;
    unsigned char nobuiltin;   /* -fno-builtin: sqrt and the like stay calls (math_call) */
    /* pecc: -ffp-contract=fast|on (1) or off (0, the default): a * b + c
       may be one fused multiply-add (peccgen.c's fma_defer) */
    unsigned char fp_contract;
    /* the file's #pragma STDC FP_CONTRACT lines, in order: by place, as a
       function's body may be read before it is compiled (fp_contract_at) */
    struct fp_pragma { const char *file; int line, on; } *fp_pragmas;
    int nb_fp_pragmas;
    /* the file's #pragma omp simd reduction(+: ...) lines (OPTI_IR: the
       for statement after one, peccgen.c's block) */
    struct fp_pragma *simd_pragmas;
    int nb_simd_pragmas;
    unsigned char ms_extensions; /* allow nested named struct w/o identifier behave like unnamed */
    unsigned char dollars_in_identifiers;  /* allows '$' char in identifiers */
    unsigned char ms_bitfields; /* if true, emulate MS algorithm for aligning bitfields */
    unsigned char reverse_funcargs; /* if true, evaluate last function arg first */
    unsigned char gnu89_inline; /* treat 'extern inline' like 'static inline' */
    unsigned char unwind_tables; /* create eh_frame section */
    unsigned char function_sections; /* -ffunction-sections: each function in .text.<name> */
    unsigned char data_sections; /* -fdata-sections: each object in .data.<name>, ... */
    int data_section_n; /* -fdata-sections: the statics of blocks named so far */

    /* warning switches */
    unsigned char warn_none;
    unsigned char warn_all;
    unsigned char warn_error;
    unsigned char warn_write_strings;
    unsigned char warn_unsupported;
    unsigned char warn_implicit_function_declaration;
    unsigned char warn_discarded_qualifiers;
    #define WARN_ON  1 /* warning is on (-Woption) */
    unsigned char warn_num; /* temp var for pecc_warning_c() */

    unsigned char option_r; /* option -r */
    unsigned char do_bench; /* option -bench */
    unsigned char just_deps; /* option -M  */
    unsigned char gen_deps; /* option -MD  */
    unsigned char include_sys_deps; /* option -MD  */
    unsigned char gen_phony_deps; /* option -MP */

    /* -g: debug information (DWARF, version dwarf) */
    unsigned char do_debug;
    unsigned char dwarf;

    /* optimizations (peccopt.c) */
    unsigned long long opt_set; /* bit (1 << OPTI_x): -f[no-]opt-x given (OPTI_COUNT <= 64) */
    unsigned long long opt_val; /* bit (1 << OPTI_x): the last of them was -fopt-x */
    unsigned char opt_trace; /* -fopt-trace: each decision to stderr */
    int opt_limit; /* -fopt-limit=N: the first N decisions of a file only; -1: all */
    int opt_count; /* the decisions made in this file */
    unsigned char opt_quiet; /* no warnings (OPTI_REGVARS' pre-scan of a function) */
    unsigned char ir_dump; /* -fopt-ir-dump: the IR of each function to stderr (OPTI_IR) */
    unsigned char vec_dump; /* -fopt-vec-dump: a line a loop header candidate to stderr, why the IR vectorizer (xv_loop) took or refused it; no change to the code */
    unsigned char self_check; /* -fopt-check: pecc checks its own facts and stops at the first wrong one (PECC-RELIABILITY.md CR1) */
    unsigned char range_trap; /* -fopt-range-trap: what OPTI_IRRANGE decides is checked at run time (a trap on the way it ruled out) */
    unsigned char check_bounds; /* -fcheck-bounds: an index into an array of known size checked (PECC-RELIABILITY.md CR7) */
    unsigned char check_undefined; /* -fcheck-undefined: a shift's count checked (PECC-RELIABILITY.md CR8) */
    unsigned char check_overflow; /* -fcheck-overflow: signed + - * checked, which wrap without it (CR8) */
    char *opt_profile; /* -fopt-profile=FILE (OPTI_IRPROFILE) */
    char *opt_profile_lib; /* -fopt-profile-lib=NAME: the profile's NAME: functions are this build's */
    void *profile; /* its functions, read at the first ask (peccopt.c) */
    unsigned char error_quiet; /* errors are counted, not printed (pecc.c: OPTI_IRCALLERS' first making) */
    int opt_quiet_stk; /* nb_stk_data when the pre-scan began */

    /* use GNU C extensions */
    unsigned char gnu_ext;
    /* use PECC extensions */
    unsigned char pecc_ext;

    unsigned char dflag; /* -dX value */
    unsigned char Pflag; /* -P switch (LINE_MACRO_OUTPUT_FORMAT) */

#ifdef PECC_TARGET_X86_64
    unsigned char nosse; /* For -mno-sse support. */
#endif
    vec_isa_t isa; /* pecc: -march= and -mssse3, -msse4.1, -mavx2, ...: ISA_* (peccvec.c) */
    vec_isa_t isa_m; /* pecc: the -mssse3, -mavx2, ... part of isa */
    vec_isa_t isa_no; /* pecc: the -mno-avx2, ... part: isa is (isa_arch | isa_m) less these
                            (each with the extensions that need it) */
    vec_isa_t isa_arch; /* pecc: -march='s extensions */
    unsigned short vec_width; /* -mprefer-vector-width=128, 256, 512: the loop vectorizer's widest (0: the target's) */
    vec_isa_t isa_neg; /* pecc: the -mno-NAME options' own bits */
    /* pecc: -fstack-protector[-strong|-all|-explicit] (SSP_*) and
       -mstack-protector-guard=global (else tls: %fs:0x28), x86_64 only */
    unsigned char ssp;
    unsigned char ssp_global;

    unsigned char has_text_addr;
    addr_t text_addr; /* address of text section */
    unsigned section_align; /* section alignment */

    char *pecc_lib_path; /* CONFIG_PECCDIR or -B option */
    char *soname; /* as specified on the command line (-soname) */
    char *rpath; /* as specified on the command line (-Wl,-rpath=) */
    char *elfint; /* -Wl,-I... on command line */
    char *elf_entryname; /* "_start" unless set */
    char *init_symbol; /* symbols to call at load-time (not used currently) */
    char *fini_symbol; /* symbols to call at unload-time (not used currently) */
    char *mapfile; /* create a mapfile (not used currently) */

    /* output type, see PECC_OUTPUT_XXX */
    int output_type;
    /* output format, see PECC_OUTPUT_FORMAT_xxx */
    int output_format;
    /* nth test to preprocess with -dt -E */
    int run_test;

    /* array of all loaded dlls (including those referenced by loaded dlls) */
    DLLReference **loaded_dlls;
    int nb_loaded_dlls;

    /* include paths */
    char **quote_include_paths; /* -iquote */
    int nb_quote_include_paths;
    char **include_paths;
    int nb_include_paths;

    char **sysinclude_paths;
    int nb_sysinclude_paths;
    char **after_include_paths; /* -idirafter: after the system ones (pecc) */
    int nb_after_include_paths;

    /* library paths */
    char **library_paths;
    int nb_library_paths;

    /* crt?.o object path */
    char **crt_paths;
    int nb_crt_paths;

    /* -D / -U options */
    CString cmdline_defs;
    /* -include options */
    CString cmdline_incl;

    /* error handling */
    int error_set_jmp_enabled;
    jmp_buf error_jmp_buf;
    char *stack_from; /* pecc: the frame the compilation started in (stack_check) */
    int nb_errors;

    /* output file for preprocessing (-E) */
    FILE *ppfp;
    /* instead of ppfp: a .pc's preprocessed text, kept in memory */
    CString *ppstr;
    /* --to-c: a .pc written as C, a .ph as a .h (peccpc.c) */
    unsigned char to_c;

    /* for -MD/-MF: collected dependencies for this compilation */
    char **target_deps;
    int nb_target_deps;

    /* compilation */
    BufferedFile *include_stack[INCLUDE_STACK_SIZE];
    BufferedFile **include_stack_ptr;

    int *ifdef_stack; /* ifdef_stack0, or more when it grew */
    int *ifdef_stack_ptr;
    int ifdef_stack_size;
    int ifdef_stack0[IFDEF_STACK_INIT];

    /* included files enclosed with #ifndef MACRO */
    int cached_includes_hash[CACHED_INCLUDES_HASH_SIZE];
    CachedInclude **cached_includes;
    int nb_cached_includes;

    /* #pragma pack stack */
    int pack_stack[PACK_STACK_SIZE];
    int *pack_stack_ptr;
    char **pragma_libs;
    int nb_pragma_libs;

    /* inline functions are stored as token lists and compiled last
       only if referenced */
    struct InlineFunc **inline_fns;
    int nb_inline_fns;

    /* sections */
    Section **sections;
    int nb_sections; /* number of sections, including first dummy section */

    Section **priv_sections;
    int nb_priv_sections; /* number of private sections */

    /* predefined sections */
    Section *text_section, *data_section, *rodata_section, *bss_section;
    Section *common_section;
    Section *cur_text_section; /* current section where function code is generated */
    Section *last_text_section; /* to handle .previous asm directive */
    /* symbol section */
    union { Section *symtab_section, *symtab; }; /* historical alias */
    /* temporary dynamic symbol sections (for dll loading) */
    Section *dynsymtab_section;
    /* exported dynamic symbol section */
    Section *dynsym;
    /* got & plt handling */
    Section *got, *plt;
    /* exception handling */
    Section *eh_frame_section;
    Section *eh_frame_hdr_section;
    unsigned long eh_start;
    /* debug sections */
    Section *dwarf_info_section;
    Section *dwarf_abbrev_section;
    Section *dwarf_line_section;
    Section *dwarf_aranges_section;
    Section *dwarf_str_section;
    Section *dwarf_line_str_section;
    int dwlo, dwhi; /* dwarf section range */
    /* debug state */
    struct _peccdbg *dState;

    /* extra attributes (eg. GOT/PLT value) for symtab symbols */
    struct sym_attr *sym_attrs;
    int nb_sym_attrs;
    /* ptr to next reloc entry reused */
    ElfW_Rel *qrel;
    #define qrel s1->qrel

    addr_t tls_start, tls_end;

    int nb_sym_versions;
    struct sym_version *sym_versions;
    int nb_sym_to_version;
    int *sym_to_version;
    int dt_verneednum;
    Section *versym_section;
    Section *verneed_section;

    /* benchmark info */
    int total_idents;
    int total_lines;
    unsigned int total_bytes;
    unsigned int total_output[4];

    /* used by pecc_load_ldscript */
    unsigned char *ld_p; /* text pointer */

    /* for warnings/errors for object files */
    const char *current_filename;

    /* used by main and pecc_parse_args only */
    struct filespec **files; /* files seen on command line */
    int nb_files; /* number thereof */
    int nb_libraries; /* number of libs thereof */
    char *outfile; /* output filename */
    char *deps_outfile; /* option -MF */
    char *deps_target; /* option -MT */
    int argc;
    char **argv;
    /* -Wl options */
    char **link_argv;
    int link_argc, link_optind;
};

struct filespec {
    unsigned short type;
    char name[1];
};

/* The current value can be: */
#define VT_VALMASK   0x003f  /* mask for value location, register or: */
#define VT_CONST     0x0030  /* constant in vc (must be first non register value) */
#define VT_LLOCAL    0x0031  /* lvalue, offset on stack */
#define VT_LOCAL     0x0032  /* offset on stack */
#define VT_CMP       0x0033  /* the value is stored in processor flags (in vc) */
#define VT_JMP       0x0034  /* value is the consequence of jmp true (even) */
#define VT_JMPI      0x0035  /* value is the consequence of jmp false (odd) */
#define VT_LVAL      0x0100  /* var is an lvalue */
#define VT_SYM       0x0200  /* a symbol value is added */
#define VT_MUSTCAST  0x0C00  /* value must be casted to be correct (used for
                                char/short stored in integer registers) */
#define VT_NONCONST  0x1000  /* VT_CONST, but not an (C standard) integer
                                constant expression */
#ifdef PECC_TARGET_X86_64
/* pecc, phase TO (OPTI_ADDR, x86_64-opt.c): an lvalue whose address
   is register + r2 * scale + c.i (r2 VT_CONST: no index); never VT_SYM. The
   scale's log2 is in the two bits below. gaddrof(), save_reg_upstack() and
   gv() turn it into an ordinary lvalue before anything else sees it. */
#define VT_ADDRX     0x0080
#define VT_ADDRX_S1  0x0040
#define VT_ADDRX_S2  0x2000
#define VT_ADDRX_MASK (VT_ADDRX | VT_ADDRX_S1 | VT_ADDRX_S2)
#endif
#if defined PECC_TARGET_X86_64
/* pecc, phase TO step 2 (OPTI_REGVARS, peccopt.c, x86_64-opt.c):
   locals in callee-saved registers. Such a local or parameter keeps
   r == VT_LOCAL | VT_LVAL; its offset c is RV_C(reg), beyond any frame
   offset, which only the back end's load() and store() read (moves to and
   from the register); anything that would use it as memory stops with an
   internal error instead (rv_no_memory). */
#define PECC_REGVARS
#define RV_BASE 0x40000000
#define RV_C(reg) (RV_BASE + ((reg) << 16))
#define RV_IS(c) ((int)(c) >= RV_BASE)
/* OPTI_FPREGS: a float or double register variable's reg is RV_FP0 + k,
   held in xmm(8 + k) */
#define RV_FP0 16
#endif
/* types */
#define VT_BTYPE       0x000f  /* mask for basic type */
#define VT_VOID             0  /* void type */
#define VT_BYTE             1  /* signed byte type */
#define VT_SHORT            2  /* short type */
#define VT_INT              3  /* integer type */
#define VT_LLONG            4  /* 64 bit integer */
#define VT_PTR              5  /* pointer */
#define VT_FUNC             6  /* function type */
#define VT_STRUCT           7  /* struct/union definition */
#define VT_FLOAT            8  /* IEEE float */
#define VT_DOUBLE           9  /* IEEE double */
#define VT_LDOUBLE         10  /* IEEE long double */
#define VT_BOOL            11  /* ISOC99 boolean type */
/* pecc, track pecc/vec (peccvec.c): a GCC vector type,
   type.ref->c elements of type type.ref->type */
#define VT_VECTOR          12
#define VT_QLONG           13  /* 128-bit integer. Only used for x86-64 ABI */
#define VT_QFLOAT          14  /* 128-bit float. Only used for x86-64 ABI */

#define VT_UNSIGNED    0x0010  /* unsigned type */
#define VT_DEFSIGN     0x0020  /* explicitly signed or unsigned */
#define VT_ARRAY       0x0040  /* array type (also has VT_PTR) */
#define VT_BITFIELD    0x0080  /* bitfield modifier */
#define VT_CONSTANT    0x0100  /* const modifier */
#define VT_VOLATILE    0x0200  /* volatile modifier */
#define VT_RESTRICT    0x0400  /* restrict modifier */
#define VT_QUAL        (VT_CONSTANT | VT_VOLATILE | VT_RESTRICT)
#define VT_VLA         0x0800  /* VLA type (also has VT_PTR and VT_ARRAY) */
#define VT_LONG        0x1000  /* long type (also has VT_INT rsp. VT_LLONG) */

/* storage */
#define VT_EXTERN  0x00002000  /* extern definition */
#define VT_STATIC  0x00004000  /* static variable */
#define VT_TYPEDEF 0x00008000  /* typedef definition */
#define VT_INLINE  0x00010000  /* inline definition */
#define VT_TLS     0x00020000  /* thread-local storage */
/* currently unused: 0x000[48]0000  */

#define VT_STRUCT_SHIFT 20     /* shift for bitfield shift values (32 - 2*6) */
#define VT_STRUCT_MASK (((1U << (6+6)) - 1) << VT_STRUCT_SHIFT | VT_BITFIELD)
#define BIT_POS(t) (((t) >> VT_STRUCT_SHIFT) & 0x3f)
#define BIT_SIZE(t) (((t) >> (VT_STRUCT_SHIFT + 6)) & 0x3f)

#define VT_UNION    (1 << VT_STRUCT_SHIFT | VT_STRUCT)
#define VT_ENUM     (2 << VT_STRUCT_SHIFT) /* integral type is an enum really */
#define VT_ENUM_VAL (3 << VT_STRUCT_SHIFT) /* integral type is an enum constant really */
/* C23 _BitInt(N), N <= 64: the integer type it is stored as, and N here
   (not with a bit-field) */
#define VT_BITINT_BASE 0x40
#define BITINT_CODE(t) (((t) & VT_BITFIELD) ? 0 : ((unsigned)(t) >> VT_STRUCT_SHIFT) & 0xfff)
#define IS_BITINT(t) (BITINT_CODE(t) > VT_BITINT_BASE && BITINT_CODE(t) <= VT_BITINT_BASE + 64)
#define BITINT_WIDTH(t) (BITINT_CODE(t) - VT_BITINT_BASE)
#define VT_BITINT(n) ((unsigned)(VT_BITINT_BASE + (n)) << VT_STRUCT_SHIFT)

#define IS_ENUM(t) ((t & VT_STRUCT_MASK) == VT_ENUM)
#define IS_ENUM_VAL(t) ((t & VT_STRUCT_MASK) == VT_ENUM_VAL)
#define IS_UNION(t) ((t & (VT_STRUCT_MASK|VT_BTYPE)) == VT_UNION)

#define VT_ATOMIC   VT_VOLATILE

/* type mask (except storage) */
#define VT_STORAGE (VT_EXTERN | VT_STATIC | VT_TYPEDEF | VT_INLINE | VT_TLS)
#define VT_TYPE (~(VT_STORAGE|VT_STRUCT_MASK))

/* symbol was created by peccasm.c first */
#define VT_ASM (VT_VOID | 4 << VT_STRUCT_SHIFT)
#define VT_ASM_FUNC (VT_VOID | 5 << VT_STRUCT_SHIFT)
#define IS_ASM_SYM(sym) (((sym)->type.t & ((VT_BTYPE|VT_STRUCT_MASK) & ~(1<<VT_STRUCT_SHIFT))) == VT_ASM)
#define IS_ASM_FUNC(t) ((t & (VT_BTYPE|VT_STRUCT_MASK)) == VT_ASM_FUNC)

/* base type is array (from typedef/typeof) */
#define VT_BT_ARRAY (6 << VT_STRUCT_SHIFT)
#define IS_BT_ARRAY(t) ((t & VT_STRUCT_MASK) == VT_BT_ARRAY)

/* general: set/get the pseudo-bitfield value for bit-mask M */
#define BFVAL(M,N) ((unsigned)((M) & ~((M) << 1)) * (N))
#define BFGET(X,M) (((X) & (M)) / BFVAL(M,1))
#define BFSET(X,M,N) ((X) = ((X) & ~(M)) | BFVAL(M,N))

/* token values */

/* conditional ops */
#define TOK_LAND  0x90
#define TOK_LOR   0x91
/* warning: the following compare tokens depend on x86 asm code */
#define TOK_ULT 0x92
#define TOK_UGE 0x93
#define TOK_EQ  0x94
#define TOK_NE  0x95
#define TOK_ULE 0x96
#define TOK_UGT 0x97
#define TOK_Nset 0x98
#define TOK_Nclear 0x99
#define TOK_LT  0x9c
#define TOK_GE  0x9d
#define TOK_LE  0x9e
#define TOK_GT  0x9f

#define TOK_ISCOND(t) (t >= TOK_LAND && t <= TOK_GT)

#define TOK_DEC     0x80 /* -- */
#define TOK_MID     0x81 /* inc/dec, to void constant */
#define TOK_INC     0x82 /* ++ */
#define TOK_UDIV    0x83 /* unsigned division */
#define TOK_UMOD    0x84 /* unsigned modulo */
#define TOK_PDIV    0x85 /* fast division with undefined rounding for pointers */
#define TOK_UMULL   0x86 /* unsigned 32x32 -> 64 mul */
#define TOK_ADDC1   0x87 /* add with carry generation */
#define TOK_ADDC2   0x88 /* add with carry use */
#define TOK_SUBC1   0x89 /* add with carry generation */
#define TOK_SUBC2   0x8a /* add with carry use */
#define TOK_SHL     '<' /* shift left */
#define TOK_SAR     '>' /* signed shift right */
#define TOK_SHR     0x8b /* unsigned shift right */
#define TOK_NEG     TOK_MID /* unary minus operation (for floats) */

#define TOK_ARROW   0xa0 /* -> */
#define TOK_DOTS    0xa1 /* three dots */
#define TOK_TWODOTS 0xa2 /* C++ token ? */
#define TOK_TWOSHARPS 0xa3 /* ## preprocessing token */
#define TOK_PLCHLDR 0xa4 /* placeholder token as defined in C99 */
#define TOK_PPJOIN  (TOK_TWOSHARPS | SYM_FIELD) /* A '##' in a macro to mean pasting */
#define TOK_SOTYPE  0xa7 /* alias of '(' for parsing sizeof (type) */

/* assignment operators */
#define TOK_A_ADD   0xb0
#define TOK_A_SUB   0xb1
#define TOK_A_MUL   0xb2
#define TOK_A_DIV   0xb3
#define TOK_A_MOD   0xb4
#define TOK_A_AND   0xb5
#define TOK_A_OR    0xb6
#define TOK_A_XOR   0xb7
#define TOK_A_SHL   0xb8
#define TOK_A_SAR   0xb9

#define TOK_ASSIGN(t) (t >= TOK_A_ADD && t <= TOK_A_SAR)
#define TOK_ASSIGN_OP(t) ("+-*/%&|^<>"[t - TOK_A_ADD])

/* tokens that carry values (in additional token string space / tokc) --> */
#define TOK_CCHAR   0xc0 /* char constant in tokc */
#define TOK_LCHAR   0xc1
#define TOK_CINT    0xc2 /* number in tokc */
#define TOK_CUINT   0xc3 /* unsigned int constant */
#define TOK_CLLONG  0xc4 /* long long constant */
#define TOK_CULLONG 0xc5 /* unsigned long long constant */
#define TOK_CLONG   0xc6 /* long constant */
#define TOK_CULONG  0xc7 /* unsigned long constant */
#define TOK_STR     0xc8 /* pointer to string in tokc */
#define TOK_LSTR    0xc9
#define TOK_CFLOAT  0xca /* float constant */
#define TOK_CDOUBLE 0xcb /* double constant */
#define TOK_CLDOUBLE 0xcc /* long double constant */
#define TOK_PPNUM   0xcd /* preprocessor number */
#define TOK_PPSTR   0xce /* preprocessor string */
#define TOK_LINENUM 0xcf /* line number info */

/* u8'', u'', U'' and u8"", u"", U"" (C11, C23) */
#define TOK_U8CHAR  0xd0
#define TOK_U16CHAR 0xd1
#define TOK_U32CHAR 0xd2
#define TOK_U8STR   0xd3
#define TOK_U16STR  0xd4
#define TOK_U32STR  0xd5
/* 5wb, 5uwb (C23): the value in tab[0..1], its _BitInt type in tab[2] */
#define TOK_CBITINT 0xd6

#define TOK_HAS_VALUE(t) ((t >= TOK_CCHAR && t <= TOK_LINENUM) \
                          || (t >= TOK_U8CHAR && t <= TOK_CBITINT))
#define TOK_IS_STR(t) (t == TOK_STR || t == TOK_LSTR \
                       || (t >= TOK_U8STR && t <= TOK_U32STR))

#define TOK_EOF       (-1)  /* end of file */
#define TOK_LINEFEED  10    /* line feed */

/* all identifiers and strings have token above that */
#define TOK_IDENT 256

enum pecc_token {
    TOK_LAST = TOK_IDENT - 1
#define DEF(id, str) ,id
#include "pecctok.h"
#undef DEF
};

/* keywords: tok >= TOK_IDENT && tok < TOK_UIDENT */
/* C23's new keywords, identifiers in older versions */
#define TOK_C23_FIRST TOK_BOOL2
#define TOK_C23_LAST TOK_TYPEOF_UNQUAL
#define C23 (pecc_state->cversion >= 202311)
#define TOK_UIDENT TOK_DEFINE

/* ------------ libpecc.c ------------ */

ST_DATA struct PECCState *pecc_state;
ST_DATA void** stk_data;
ST_DATA int nb_stk_data;
ST_DATA int g_debug;

/* public functions currently used by the pecc main function */
ST_FUNC char *pstrcpy(char *buf, size_t buf_size, const char *s);
ST_FUNC char *pstrcat(char *buf, size_t buf_size, const char *s);
ST_FUNC char *pstrncpy(char *out, size_t buf_size, const char *s, size_t num);
PUB_FUNC char *pecc_basename(const char *name);
PUB_FUNC char *pecc_fileextension (const char *name);

/* all allocations - even MEM_DEBUG - use these */
PUB_FUNC void pecc_free(void *ptr);
PUB_FUNC void *pecc_malloc(unsigned long size);
PUB_FUNC void *pecc_mallocz(unsigned long size);
PUB_FUNC void *pecc_realloc(void *ptr, unsigned long size);
PUB_FUNC char *pecc_strdup(const char *str);

#ifdef MEM_DEBUG
#define pecc_free(ptr)           pecc_free_debug(ptr)
#define pecc_malloc(size)        pecc_malloc_debug(size, __FILE__, __LINE__)
#define pecc_mallocz(size)       pecc_mallocz_debug(size, __FILE__, __LINE__)
#define pecc_realloc(ptr,size)   pecc_realloc_debug(ptr, size, __FILE__, __LINE__)
#define pecc_strdup(str)         pecc_strdup_debug(str, __FILE__, __LINE__)
PUB_FUNC void pecc_free_debug(void *ptr);
PUB_FUNC void *pecc_malloc_debug(unsigned long size, const char *file, int line);
PUB_FUNC void *pecc_mallocz_debug(unsigned long size, const char *file, int line);
PUB_FUNC void *pecc_realloc_debug(void *ptr, unsigned long size, const char *file, int line);
PUB_FUNC char *pecc_strdup_debug(const char *str, const char *file, int line);
#endif

#if CONFIG_PECC_POSIX
ST_FUNC void libc_free(void *ptr);
#endif
/* defined to be not used */
#define free(p) use_pecc_free(p)
#define malloc(s) use_pecc_malloc(s)
#define realloc(p, s) use_pecc_realloc(p, s)
#undef strdup
#define strdup(s) use_pecc_strdup(s)
PUB_FUNC int _pecc_error_noabort(const char *fmt, ...) PRINTF_LIKE(1,2);
PUB_FUNC NORETURN void _pecc_error(const char *fmt, ...) PRINTF_LIKE(1,2);
PUB_FUNC void _pecc_warning(const char *fmt, ...) PRINTF_LIKE(1,2);
#define pecc_internal_error(msg) \
    pecc_error("internal compiler error in %s:%d: %s", __FUNCTION__,__LINE__,msg)

/* other utilities */
ST_FUNC void dynarray_add(void *ptab, int *nb_ptr, void *data);
ST_FUNC void dynarray_reset(void *pp, int *n);
ST_INLN void cstr_ccat(CString *cstr, int ch);
ST_FUNC void cstr_cat(CString *cstr, const char *str, int len);
ST_FUNC void cstr_ucat(CString *cstr, int ch, int size);
ST_FUNC int str_tok_size(int t);
ST_FUNC int str_tok_source(CString *raw);
ST_FUNC void str_reparse(CString *out, const char *raw, int size);
ST_FUNC void cstr_new(CString *cstr);
ST_FUNC void cstr_free(CString *cstr);
ST_FUNC int cstr_printf(CString *cs, const char *fmt, ...) PRINTF_LIKE(2,3);
ST_FUNC int cstr_vprintf(CString *cstr, const char *fmt, va_list ap);
ST_FUNC void cstr_reset(CString *cstr);
ST_FUNC void stack_check(void);
ST_FUNC void pecc_open_bf(PECCState *s1, const char *filename, int initlen);
ST_FUNC int pecc_open(PECCState *s1, const char *filename);
ST_FUNC void pecc_close(void);

/* mark a memory pointer on stack for cleanup after errors */
#define stk_push(p) dynarray_add(&stk_data, &nb_stk_data, p)
#define stk_pop() (--nb_stk_data)
/* mark CString on stack for cleanup errors */
#define cstr_new_s(cstr) (cstr_new(cstr), stk_push(&(cstr)->data))
#define cstr_free_s(cstr) (cstr_free(cstr), stk_pop())

ST_FUNC int pecc_add_file_internal(PECCState *s1, const char *filename, int flags);
/* Personal C's front (peccpc.c, pc/): a .pc's preprocessed text checked and
   lowered to C, or a .ph as written made a .h for C (header). The C,
   malloc'd, in *c and *len; the number of errors back, their messages
   printed. Weak: what builds libpecc.c without it (the tests' builds of
   pecc.c alone) refuses Personal C */
int pecc_pc_front(const char *text, const char *name, int header, char **c, size_t *len)
    __attribute__((weak));
/* flags: */
#define AFF_PRINT_ERROR     0x10 /* print error if file not found */
#define AFF_REFERENCED_DLL  0x20 /* load a referenced dll from another dll */
#define AFF_TYPE_BIN        0x40 /* file to add is binary */
#define AFF_WHOLE_ARCHIVE   0x80 /* load all objects from archive */
#define AFF_PC_LOWERED      0x200 /* C a .pc was lowered to: its preprocessing done, no -D or -include again */
/* s->filetype: */
#define AFF_TYPE_NONE   0
#define AFF_TYPE_C      1
#define AFF_TYPE_ASM    2
#define AFF_TYPE_ASMPP  4
#define AFF_TYPE_LIB    8
#define AFF_TYPE_PC     0x100 /* Personal C: .pc, .ph (peccpc.c) */
#define AFF_TYPE_MASK   (7 | AFF_TYPE_BIN | AFF_TYPE_PC)
/* values from pecc_object_type(...) */
#define AFF_BINTYPE_REL 1
#define AFF_BINTYPE_DYN 2
#define AFF_BINTYPE_AR  3

/* return value of pecc_add_file_internal(): 0, -1, or FILE_NOT_FOUND */
#define FILE_NOT_FOUND -2
#define FILE_NOT_RECOGNIZED -3 /* unrecognized file type */

ST_FUNC int pecc_add_crt(PECCState *s, const char *filename);
ST_FUNC int pecc_add_dll(PECCState *s, const char *filename, int flags);
ST_FUNC int pecc_add_support(PECCState *s1, const char *filename);
ST_FUNC void pecc_add_pragma_libs(PECCState *s1);
PUB_FUNC int pecc_add_library_err(PECCState *s, const char *f);
PUB_FUNC void pecc_print_stats(PECCState *s, unsigned total_time);
PUB_FUNC int pecc_parse_args(PECCState *s, int *argc, char ***argv);
# define pecc_fopen fopen
# define pecc_fclose fclose
ST_FUNC DLLReference *pecc_add_dllref(PECCState *s1, const char *dllname, int level);
ST_FUNC char *pecc_load_text(FILE *fp);
/* for #pragma once */
ST_FUNC int normalized_PATHCMP(const char *f1, const char *f2);
/* the current directory into buf ("" when it cannot) */
ST_FUNC char *pecc_getcwd(char *buf, int size);

/* pecc_parse_args return codes: */
#define OPT_HELP 1
#define OPT_HELP2 2
#define OPT_V 3
#define OPT_PRINT_DIRS 4
#define OPT_AR 5

/* ------------ peccpp.c ------------ */

ST_DATA struct BufferedFile *file;
ST_DATA int tok;
ST_DATA CValue tokc;
ST_DATA const int *macro_ptr;
ST_DATA int parse_flags;
ST_DATA int tok_flags;
ST_DATA CString tokcstr; /* current parsed string, if any */

/* display benchmark infos */
ST_DATA int tok_ident;
ST_DATA TokenSym **table_ident;
ST_DATA int pp_expr;

#define TOK_FLAG_BOL   0x0001 /* beginning of line before */
#define TOK_FLAG_BOF   0x0002 /* beginning of file before */
#define TOK_FLAG_ENDIF 0x0004 /* a endif was found matching starting #ifdef */

#define PARSE_FLAG_PREPROCESS 0x0001 /* activate preprocessing */
#define PARSE_FLAG_TOK_NUM    0x0002 /* return numbers instead of TOK_PPNUM */
#define PARSE_FLAG_LINEFEED   0x0004 /* line feed is returned as a
                                        token. line feed is also
                                        returned at eof */
#define PARSE_FLAG_ASM_FILE 0x0008 /* we processing an asm file: '#' can be used for line comment, etc. */
#define PARSE_FLAG_SPACES     0x0010 /* next() returns space tokens (for -E) */
#define PARSE_FLAG_ACCEPT_STRAYS 0x0020 /* next() returns '\\' token */
#define PARSE_FLAG_TOK_STR    0x0040 /* return parsed strings instead of TOK_PPSTR */

/* isidnum_table flags: */
#define IS_SPC 1
#define IS_ID  2
#define IS_NUM 4

enum line_macro_output_format {
    LINE_MACRO_OUTPUT_FORMAT_GCC,
    LINE_MACRO_OUTPUT_FORMAT_NONE,
    LINE_MACRO_OUTPUT_FORMAT_STD,
    LINE_MACRO_OUTPUT_FORMAT_P10 = 11
};

ST_FUNC TokenSym *tok_alloc(const char *str, int len);
ST_FUNC int tok_alloc_const(const char *str);
ST_FUNC const char *get_tok_str(int v, CValue *cv);
ST_FUNC void begin_macro(TokenString *str, int alloc);
ST_FUNC void end_macro(void);
ST_FUNC int set_idnum(int c, int val);
ST_INLN void tok_str_new(TokenString *s);
ST_FUNC TokenString *tok_str_alloc(void);
ST_FUNC void tok_str_free(TokenString *s);
ST_FUNC void tok_str_free_str(int *str);
ST_FUNC void tok_str_add(TokenString *s, int t);
ST_FUNC void tok_str_add_tok(TokenString *s);
ST_FUNC void tok_str_add2(TokenString *s, int t, CValue *cv);
ST_FUNC void tok_str_idents(TokenString *str, void (*fn)(int v));
ST_INLN void define_push(int v, int macro_type, int *str, Sym *first_arg);
ST_FUNC void define_undef(Sym *s);
ST_INLN Sym *define_find(int v);
ST_FUNC void free_defines(Sym *b);
ST_FUNC void parse_define(void);
ST_FUNC void skip_to_eol(int warn);
ST_FUNC void preprocess(int is_bof);
ST_FUNC void next(void);
ST_INLN void unget_tok(int last_tok);
ST_FUNC void preprocess_start(PECCState *s1, int filetype);
ST_FUNC void preprocess_end(PECCState *s1);
ST_FUNC void peccpp_new(PECCState *s);
ST_FUNC void peccpp_delete(PECCState *s);
ST_FUNC void peccpp_putfile(const char *filename);
ST_FUNC int pecc_preprocess(PECCState *s1);
ST_FUNC void skip(int c);
ST_FUNC NORETURN void expect(const char *msg);
ST_FUNC void pp_error(CString *cs);

/* space excluding newline */
static inline int is_space(int ch) {
    return ch == ' ' || ch == '\t' || ch == '\v' || ch == '\f' || ch == '\r';
}
static inline int isid(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static inline int isnum(int c) {
    return c >= '0' && c <= '9';
}
static inline int isoct(int c) {
    return c >= '0' && c <= '7';
}
static inline int toup(int c) {
    return (c >= 'a' && c <= 'z') ? c - 'a' + 'A' : c;
}

/* ------------ peccgen.c ------------ */

#define SYM_POOL_NB (8192 / sizeof(Sym))

ST_DATA Sym *global_stack;
ST_DATA Sym *local_stack;
ST_DATA Sym *local_label_stack;
ST_DATA Sym *global_label_stack;
ST_DATA Sym *define_stack;
ST_DATA CType int_type, func_old_type, char_pointer_type;
ST_DATA SValue *vtop;
ST_DATA int rsym, anon_sym, ind, loc;
ST_DATA char debug_modes;

ST_DATA int nocode_wanted; /* true if no code generation wanted for an expression */
ST_DATA int global_expr;  /* true if compound literals must be allocated globally (used during initializers parsing */
ST_DATA CType func_vt; /* current function return type (used by return instruction) */
ST_DATA int func_var; /* true if current function is variadic */
ST_DATA int func_vc; /* stack address for implicit struct return storage */
ST_DATA int func_ind; /* function start address */
ST_DATA const char *funcname;

/* pecc: -fstack-protector:
   PECCState.ssp, and what the current function's body has (ssp_has, which
   gfunc_prolog() clears), gcc's classes of locals */
#define SSP_DEFAULT  1 /* -fstack-protector */
#define SSP_STRONG   2 /* -fstack-protector-strong */
#define SSP_ALL      3 /* -fstack-protector-all */
#define SSP_EXPLICIT 4 /* -fstack-protector-explicit: attribute((stack_protect)) only */
#define SSP_HAS_CHARBUF 1 /* a char array of 8 bytes or more, also in a struct or union */
#define SSP_HAS_ARRAY   2 /* any array, also in a struct or union */
#define SSP_HAS_ADDR    4 /* a local whose address is taken, or a call's return slot */
#define SSP_HAS_ALLOCA  8 /* a VLA or a call to alloca */
ST_DATA int ssp_has;
ST_FUNC int ssp_protect(Sym *func_sym);

ST_FUNC void peccgen_init(PECCState *s1);
ST_FUNC int peccgen_compile(PECCState *s1);
ST_FUNC void peccgen_finish(PECCState *s1);
ST_FUNC void check_vstack(void);

ST_INLN int is_float(int t);
ST_FUNC int ieee_finite(double d);
ST_FUNC int exact_log2p1(int i);
ST_FUNC void test_lvalue(void);

ST_FUNC ElfSym *elfsym(Sym *);
ST_FUNC void update_storage(Sym *sym);
ST_FUNC void put_extern_sym2(Sym *sym, int sh_num, addr_t value, unsigned long size, int can_add_underscore);
ST_FUNC void put_extern_sym(Sym *sym, Section *section, addr_t value, unsigned long size);
ST_FUNC Section *func_text_section(Sym *sym);
#if PTR_SIZE == 4
ST_FUNC void greloc(Section *s, Sym *sym, unsigned long offset, int type);
#endif
ST_FUNC void greloca(Section *s, Sym *sym, unsigned long offset, int type, addr_t addend);

ST_INLN void sym_free(Sym *sym);
ST_FUNC Sym *sym_push(int v, CType *type, int r, int c);
ST_FUNC void sym_pop(Sym **ptop, Sym *b, int keep);
ST_FUNC Sym *sym_push2(Sym **ps, int v, int t, int c);
ST_FUNC Sym *sym_find2(Sym *s, int v);
ST_INLN Sym *sym_find(int v);
ST_FUNC Sym *label_find(int v);
ST_FUNC Sym *label_push(Sym **ptop, int v, int flags);
ST_FUNC void label_pop(Sym **ptop, Sym *slast, int keep);
ST_INLN Sym *struct_find(int v);

ST_FUNC Sym *global_identifier_push(int v, int t, int c);
ST_FUNC Sym *external_global_sym(int v, CType *type);
ST_FUNC Sym *external_helper_sym(int v);
ST_FUNC void vpush_helper_func(int v);
ST_FUNC void vset(CType *type, int r, int v);
ST_FUNC void vset_VT_CMP(int op);
ST_FUNC void vpushi(int v);
ST_FUNC void vpushv(SValue *v);
ST_FUNC void vpushsym(CType *type, Sym *sym);
ST_FUNC void vswap(void);
ST_FUNC void vrott(int n);
ST_FUNC void vrotb(int n);
ST_FUNC void vrev(int n);
ST_FUNC void vpop(void);
#if PTR_SIZE == 4
ST_FUNC void lexpand(void);
#endif
ST_FUNC void save_reg(int r);
ST_FUNC void save_reg_upstack(int r, int n);
ST_FUNC int get_reg(int rc);
ST_FUNC void save_regs(int n);
ST_FUNC void gaddrof(void);
ST_FUNC int gv(int rc);
ST_FUNC void gv2(int rc1, int rc2);
ST_FUNC void gen_op(int op);
ST_FUNC int type_size(CType *type, int *a);
ST_FUNC void mk_pointer(CType *type);
ST_FUNC void vstore(void);
ST_FUNC void inc(int post, int c);
ST_FUNC CString* parse_mult_str(const char *msg);
ST_FUNC CString* parse_asm_str(void);
ST_FUNC void indir(void);
ST_FUNC void unary(void);
ST_FUNC void gexpr(void);
ST_FUNC int expr_const(void);
/* (pecc: also the vector code's constants, x86_64-vgen.c) */
ST_FUNC Sym *get_sym_ref(CType *type, Section *sec, unsigned long offset, unsigned long size);
#if defined PECC_TARGET_X86_64
ST_FUNC int classify_x86_64_va_arg(CType *ty);
ST_FUNC int gfunc_ret_part(CType *vt, int i, CType *pt);
/* the alignment gcc's callee may assume of the place a result of type vt
   returned in memory is written to (above 16: more than pecc's frame gives) */
ST_FUNC int gfunc_sret_align(CType *vt);
#endif
ST_FUNC SValue *vstack_first(void);
#ifdef PECC_TARGET_X86_64
/* pecc, phase TO: x86_64-opt.c (OPTI_ADDR), and what it uses */
ST_FUNC void gen_cast_s(int t);
ST_FUNC int gen_index_addrx(void);
ST_FUNC int gen_field_addrx(CType *type, int offset);
ST_FUNC int gen_index_lea(void);
ST_FUNC void addrx_flatten(SValue *sv);
ST_FUNC void addrx_save(SValue *sv, int l);
ST_FUNC int addrx_target(SValue *sv, int rc);
/* OPTI_INPLACE, OPTI_ROTATE: a label or a recorded address at pos */
ST_FUNC void opt_code_mark(int pos);
#endif
ST_FUNC Sym *gfunc_set_param(Sym *s, int c, int byref);

/* ------------ peccvec.c (pecc, track pecc/vec) ------------ */
/* GCC's vector types. A vector
   whose size the back end takes in a register (gen_vec_size_ok) is a
   value like a float: an lvalue, or in a vector register; any other is
   kept in memory and handled as a struct is (VEC_MEM) */
#define IS_VECTOR(t) (((t) & VT_BTYPE) == VT_VECTOR)
#define VEC_ELEM(ty) (&(ty)->ref->type)
#define VEC_COUNT(ty) ((ty)->ref->c)
#define VEC_MEM(ty) (IS_VECTOR((ty)->t) && !vec_in_reg(ty))
/* passed and returned as a struct is, not in a vector register */
#define VEC_SRET(ty) (IS_VECTOR((ty)->t) && !gen_vec_abi_reg(ty))
/* the instruction set extensions beyond the baseline (x86_64: SSE2) of
   -march=, -m options and __attribute__((target("..."))) */
#define ISA_SSE3     0x001
#define ISA_SSSE3    0x002
#define ISA_SSE41    0x004
#define ISA_SSE42    0x008
#define ISA_AVX      0x010
#define ISA_AVX2     0x020
#define ISA_FMA      0x040
#define ISA_AVX512F  0x080
#define ISA_AVX512BW 0x100
#define ISA_AVX512VL 0x200
#define ISA_AVX512DQ 0x400
#define ISA_POPCNT   0x800
#define ISA_BMI1     0x1000
#define ISA_BMI2     0x2000
#define ISA_LZCNT    0x4000
#define ISA_MOVBE    0x8000
#define ISA_F16C     0x10000
#define ISA_PCLMUL   0x20000 /* carry-less multiplication (in no x86-64 level) */
#define ISA_CX16     0x40000 /* cmpxchg16b */
#define ISA_XSAVE    0x80000 /* xsave, xrstor, xgetbv, xsetbv */
#define ISA_CRC32    0x100000 /* SSE4.2's crc32 alone (-mcrc32; sse4.2 has it) */
#define ISA_SAHF     0x200000 /* lahf and sahf in 64-bit mode */
#define ISA_AVX512CD 0x400000
/* AVX-512 beyond x86-64-v4 (in no level), and the wide forms of GFNI, AES
   and carry-less multiplication: a function has them by its target, a -m
   option or a CPU name */
#define ISA_AVX512VNNI       0x800000
#define ISA_AVX512VBMI       0x1000000
#define ISA_AVX512VBMI2      0x2000000
#define ISA_AVX512IFMA       0x4000000
#define ISA_AVX512BITALG     0x8000000
#define ISA_AVX512VPOPCNTDQ  0x10000000
#define ISA_AVX512BF16       0x20000000
#define ISA_AVX512VP2INTERSECT 0x40000000
#define ISA_GFNI             0x80000000ull
#define ISA_VAES             0x100000000ull
#define ISA_VPCLMULQDQ       0x200000000ull
#define ISA_NBITS    34
/* the x86-64 levels (psABI's x86-64-v2, -v3, -v4; the baseline is 0) */
#define ISA_V2 (ISA_SSE3 | ISA_SSSE3 | ISA_SSE41 | ISA_SSE42 | ISA_POPCNT | ISA_CX16 | ISA_CRC32 \
                | ISA_SAHF)
#define ISA_V3 (ISA_V2 | ISA_AVX | ISA_AVX2 | ISA_FMA | ISA_BMI1 | ISA_BMI2 | ISA_LZCNT \
                | ISA_MOVBE | ISA_F16C | ISA_XSAVE)
#define ISA_V4 (ISA_V3 | ISA_AVX512F | ISA_AVX512BW | ISA_AVX512VL | ISA_AVX512DQ | ISA_AVX512CD)
/* what -mgeneral-regs-only keeps: the extensions of general registers */
#define ISA_SCALAR (ISA_POPCNT | ISA_BMI1 | ISA_BMI2 | ISA_LZCNT | ISA_MOVBE | ISA_CX16 | ISA_XSAVE \
                    | ISA_CRC32 | ISA_SAHF)
/* pecc's level without -march (pecc builds for x86-64-v3) */
#ifndef PECC_DEFAULT_ISA
# define PECC_DEFAULT_ISA ISA_V3
#endif
#ifndef CONFIG_PECC_CPU_LEVEL
# define CONFIG_PECC_CPU_LEVEL 0 /* 1: the level of the CPU pecc runs on instead */
#endif
ST_DATA vec_isa_t vec_isa; /* pecc_state->isa | the current function's */
/* the current function wrote the upper half of a ymm (or zmm) register:
   vzeroupper before its calls and its return from there on (x86_64) */
ST_DATA int vec_ymm;
/* the code of a builtin is being made: its vectors of 32 bytes are in
   registers with AVX alone too, which has instructions for them, while
   those of the program are in memory (gen_vec_size_ok) */
ST_DATA int vec_of_bi;
ST_FUNC int vec_in_reg(CType *type);
ST_FUNC void vec_make(CType *res, CType *elem, int n);
ST_FUNC int vec_isa_parse(const char *s, vec_isa_t *isa);
ST_FUNC vec_isa_t vec_isa_native(void); /* -march=native: the host's level */
#if CONFIG_PECC_CPU_LEVEL
ST_FUNC vec_isa_t vec_isa_level(vec_isa_t isa); /* the x86-64 level isa has, without what is beyond it */
#endif
ST_FUNC int vec_isa_option(PECCState *s, const char *opt); /* -march=, -m<ext>, -mno-<ext> */
ST_FUNC vec_isa_t vec_isa_of(vec_isa_t func_isa);
ST_FUNC void vec_isa_note(PECCState *s1);
/* the back end's part: x86_64-vgen.c, arm64-vgen.c; peccvec.c has stubs
   (no vector registers) for the others. Each gen_vec_* returns 0 and
   changes nothing when it cannot do the operation (peccvec.c then does it
   element by element in memory) */
ST_FUNC int gen_vec_size_ok(int size);  /* such a vector in a register */
ST_FUNC int gen_vec_abi_reg(CType *type); /* passed in a vector register */
#ifdef PECC_TARGET_X86_64
ST_FUNC int gen_cvt_u64(int t);
#endif
ST_FUNC int gen_vec_halves(CType *type); /* in a register, but its operators work on halves */
ST_FUNC int gen_vec_op(int op, CType *type);  /* vtop[-1] op vtop[0] */
ST_FUNC int gen_vec_shift(int op, CType *type); /* vtop[-1] op int vtop[0] */
ST_FUNC int gen_vec_cmp(int op, CType *type);  /* the mask */
ST_FUNC int gen_vec_unop(int op, CType *type); /* '-', '~' */
ST_FUNC int gen_vec_splat(CType *type);  /* vtop scalar of the element type */
ST_FUNC int gen_vec_shuffle(CType *type, CType *rtype, int *idx);
ST_FUNC int gen_vec_convert(CType *type); /* vtop to type, element-wise */
ST_FUNC int gen_vec_extract(int i); /* vtop[i], vtop in a register */
/* __builtin_ia32_... (x86_64), __builtin_neon_... (arm64): the builtin's
   index and signature (peccvec.c's vec_builtin reads it), -1 if none; its
   code, the arguments converted at vtop (imm: the constant one) */
ST_FUNC int gen_vec_bi_find(const char *name, const char **sig);
ST_FUNC int gen_vec_bi_has(const char *name); /* found, and the target has it */
ST_FUNC void gen_vec_bi_emit(int index, int imm, int rnd, int wzero);
ST_FUNC int gen_vec_bi_zero(int at); /* vtop only zeros made since ind was at: taken back */
/* target_clones: f a jump through a pointer to the first clone whose
   features (mask, pecc's runtime's) the CPU has, the last the default */
ST_FUNC void gen_vec_dispatch(Sym *f, int n, Sym **clone, unsigned long long *mask);

/* ------------ peccelf.c ------------ */

#define PECC_OUTPUT_FORMAT_ELF    0 /* default output format: ELF */
#define PECC_OUTPUT_FORMAT_BINARY 1 /* binary image output */
#define PECC_OUTPUT_DYN           PECC_OUTPUT_DLL

#define ARMAG  "!<arch>\n"    /* For COFF and a.out archives */

ST_FUNC void peccelf_new(PECCState *s);
ST_FUNC void peccelf_delete(PECCState *s);
ST_FUNC void peccelf_begin_file(PECCState *s1);
ST_FUNC void peccelf_end_file(PECCState *s1);
ST_FUNC Section *new_section(PECCState *s1, const char *name, int sh_type, int sh_flags);
ST_FUNC void section_realloc(Section *sec, unsigned long new_size);
ST_FUNC size_t section_add(Section *sec, addr_t size, int align);
ST_FUNC void *section_ptr_add(Section *sec, addr_t size);
ST_FUNC Section *find_section(PECCState *s1, const char *name);
ST_FUNC Section *own_section(PECCState *s1, const char *base, int sh_type, int sh_flags,
                             const char *name);
ST_FUNC Section *merge_section(PECCState *s1, int es, int strings);
ST_FUNC void free_section(Section *s);
ST_FUNC Section *new_symtab(PECCState *s1, const char *symtab_name, int sh_type, int sh_flags, const char *strtab_name, const char *hash_name, int hash_sh_flags);
ST_FUNC void init_symtab(Section *s);

ST_FUNC int put_elf_str(Section *s, const char *sym);
ST_FUNC int put_elf_sym(Section *s, addr_t value, unsigned long size, int info, int other, int shndx, const char *name);
ST_FUNC int set_elf_sym(Section *s, addr_t value, unsigned long size, int info, int other, int shndx, const char *name);
ST_FUNC int find_elf_sym(Section *s, const char *name);
ST_FUNC void put_elf_reloc(Section *symtab, Section *s, unsigned long offset, int type, int symbol);
ST_FUNC void put_elf_reloca(Section *symtab, Section *s, unsigned long offset, int type, int symbol, addr_t addend);

ST_FUNC void resolve_common_syms(PECCState *s1);
ST_FUNC void relocate_syms(PECCState *s1, Section *symtab, int do_resolve);
ST_FUNC void relocate_sections(PECCState *s1);

ST_FUNC int close_written(FILE *f);
ST_FUNC long full_read(FILE *fp, void *buf, size_t count);
ST_FUNC void *load_data(FILE *fp, unsigned long file_offset, unsigned long size);
ST_FUNC int pecc_object_type(FILE *fp, ElfW(Ehdr) *h);
ST_FUNC int pecc_load_object_file(PECCState *s1, FILE *fp, unsigned long file_offset);
ST_FUNC int pecc_load_archive(PECCState *s1, FILE *fp, int alacarte);
ST_FUNC void add_array(PECCState *s1, const char *sec, int c);

ST_FUNC struct sym_attr *get_sym_attr(PECCState *s1, int index, int alloc);
ST_FUNC int set_global_sym(PECCState *s1, const char *name, Section *sec, addr_t offs);

/* Browse each elem of type <type> in section <sec> starting at elem <startoff>
   using variable <elem> */
#define for_each_elem(sec, startoff, elem, type) \
    for (elem = (type *) sec->data + startoff; \
         elem < (type *) (sec->data + sec->data_offset); elem++)

ST_FUNC int pecc_load_dll(PECCState *s1, FILE *fp, const char *filename, int level);
ST_FUNC int pecc_load_ldscript(PECCState *s1, FILE *fp);
ST_FUNC void peccelf_add_crtbegin(PECCState *s1);
ST_FUNC void peccelf_add_crtend(PECCState *s1);
ST_FUNC void pecc_add_runtime(PECCState *s1);

/* ------------ xxx-link.c ------------ */

ST_FUNC int code_reloc (int reloc_type);
ST_FUNC int gotplt_entry_type (int reloc_type);
/* Whether to generate a GOT/PLT entry and when. NO_GOTPLT_ENTRY is first so
   that unknown relocation don't create a GOT or PLT entry */
enum gotplt_entry {
    NO_GOTPLT_ENTRY,    /* never generate (eg. GLOB_DAT & JMP_SLOT relocs) */
    AUTO_GOTPLT_ENTRY,  /* generate if sym is UNDEF */
    ALWAYS_GOTPLT_ENTRY /* always generate (eg. PLTOFF relocs) */
};
#define NEED_RELOC_TYPE
ST_FUNC unsigned create_plt_entry(PECCState *s1, unsigned got_offset, struct sym_attr *attr);
ST_FUNC void relocate_plt(PECCState *s1);
ST_FUNC void build_got_entries(PECCState *s1, int got_sym); /* in peccelf.c */
#define NEED_BUILD_GOT

ST_FUNC void relocate(PECCState *s1, ElfW_Rel *rel, int type, unsigned char *ptr, addr_t addr, addr_t val);

/* ------------ xxx-gen.c ------------ */
ST_DATA const char * const target_machine_defs;
#ifdef PECC_TARGET_X86_64
/* pecc, phase TO: set per function (OPTI_REGS, x86_64-opt.c) */
ST_DATA int reg_classes[NB_REGS];
#else
ST_DATA const int reg_classes[NB_REGS];
#endif

ST_FUNC void gsym_addr(int t, int a);
ST_FUNC void gsym(int t);
ST_FUNC void load(int r, SValue *sv);
ST_FUNC void store(int r, SValue *v);
ST_FUNC int gfunc_sret(CType *vt, int variadic, CType *ret, int *align, int *regsize);
ST_FUNC void gfunc_call(int nb_args);
ST_FUNC void gfunc_prolog(Sym *func_sym);
ST_FUNC void gfunc_epilog(void);
ST_FUNC void gen_fill_nops(int);
ST_FUNC int gjmp(int t);
ST_FUNC void gjmp_addr(int a);
ST_FUNC int gjmp_cond(int op, int t);
ST_FUNC int gjmp_append(int n, int t);
ST_FUNC void gen_opi(int op);
ST_FUNC void gen_opf(int op);
/* pecc: C library math and bit functions as instructions
   (peccgen.c's math_call). gen_mathf_has: the target does op on operands
   of basic type bt (VT_FLOAT, VT_DOUBLE; VT_INT, VT_LLONG; VT_SHORT for
   MATHF_BSWAP's 16 bits); gen_mathf:
   does it on the op's operands at vtop (one, two or three, in argument
   order), its result in their place (the caller gives it its type) */
enum { MATHF_SQRT, MATHF_FABS, MATHF_FLOOR, MATHF_CEIL, MATHF_TRUNC, MATHF_ROUND, MATHF_RINT,
       MATHF_NEARBYINT, MATHF_COPYSIGN, MATHF_FMIN, MATHF_FMAX, MATHF_FMA, MATHF_LRINT,
       MATHF_POPCOUNT, MATHF_PARITY, MATHF_CLZ, MATHF_CTZ, MATHF_FFS, MATHF_BSWAP,
       MATHF_CRC32, /* a CRC-32C (Castagnoli) taken on by the second operand's 8, 16, 32 or 64 bits (its type) */
       /* the general-register intrinsics (x86gprintrin.h): the instruction
          of that name, 32 or 64 bits (the first operand's type; rotates
          also 8 and 16); tzcnt and lzcnt of 0 the width */
       MATHF_TZCNT, MATHF_LZCNT, MATHF_ANDN, MATHF_BLSR, MATHF_BLSMSK, MATHF_BLSI, MATHF_BEXTR,
       MATHF_BZHI, MATHF_PDEP, MATHF_PEXT, MATHF_MULX, MATHF_ROL, MATHF_ROR,
       /* never folded: rdtsc, rdtscp, rdpmc, pause, xgetbv, xsetbv, xsave,
          xrstor, fxsave, fxrstor (64: REX.W's forms), the flags read and
          written (pushf, popf) */
       MATHF_RDTSC, MATHF_RDTSCP, MATHF_RDPMC, MATHF_PAUSE, MATHF_XGETBV, MATHF_XSETBV,
       MATHF_XSAVE, MATHF_XRSTOR, MATHF_XSAVE64, MATHF_XRSTOR64, MATHF_FXSAVE, MATHF_FXRSTOR,
       MATHF_FXSAVE64, MATHF_FXRSTOR64, MATHF_RDFLAGS, MATHF_WRFLAGS,
       MATHF_PREFETCH /* __builtin_prefetch: the address, rw and locality (constants) */ };
ST_FUNC int gen_mathf_has(int op, int bt);
ST_FUNC int gen_has_builtin(int t); /* __has_builtin(t) (peccgen.c) */
ST_FUNC int gen_has_attribute(int t); /* __has_attribute(t) (peccgen.c) */
ST_FUNC void gen_mathf(int op);
ST_FUNC void gen_cvt_ftoi(int t);
ST_FUNC void gen_cvt_itof(int t);
ST_FUNC void gen_cvt_ftof(int t);
ST_FUNC void ggoto(void);
ST_FUNC void o(unsigned int c);
ST_FUNC void gen_vla_sp_save(int addr);
ST_FUNC void gen_vla_sp_restore(int addr);
ST_FUNC void gen_vla_alloc(CType *type, int align);

static inline uint16_t read16le(unsigned char *p) {
    return p[0] | (uint16_t)p[1] << 8;
}
static inline void write16le(unsigned char *p, uint16_t x) {
    p[0] = x & 255;  p[1] = x >> 8 & 255;
}
static inline uint32_t read32le(unsigned char *p) {
  return read16le(p) | (uint32_t)read16le(p + 2) << 16;
}
static inline void write32le(unsigned char *p, uint32_t x) {
    write16le(p, x);  write16le(p + 2, x >> 16);
}
static inline void add32le(unsigned char *p, int32_t x) {
    write32le(p, read32le(p) + x);
}
static inline uint64_t read64le(unsigned char *p) {
  return read32le(p) | (uint64_t)read32le(p + 4) << 32;
}
static inline void write64le(unsigned char *p, uint64_t x) {
    write32le(p, x);  write32le(p + 4, x >> 32);
}
static inline void add64le(unsigned char *p, int64_t x) {
    write64le(p, read64le(p) + x);
}
/* ------------ x86_64-gen.c: the code emitters x86-asm.c shares ------------ */
#if defined PECC_TARGET_X86_64
ST_FUNC void g(int c);
ST_FUNC void gen_le16(int c);
ST_FUNC void gen_le32(int c);
#endif
#if defined PECC_TARGET_X86_64
ST_FUNC void gen_addr32(int r, Sym *sym, int c);
ST_FUNC void gen_addrpc32(int r, Sym *sym, int c);
ST_FUNC void gen_cvt_csti(int t);
#endif

/* ------------ x86_64-gen.c ------------ */
#ifdef PECC_TARGET_X86_64
ST_FUNC void gen_opl(int op);
ST_FUNC void gen_cvt_sxtw(void);
ST_FUNC void gen_cvt_csti(int t);
#endif

/* ------------ arm-gen.c ------------ */

/* ------------ arm64-gen.c ------------ */
#ifdef PECC_TARGET_ARM64
ST_FUNC void gen_opl(int op);
ST_FUNC void gfunc_return(CType *func_type);
ST_FUNC void gen_va_start(void);
ST_FUNC void gen_va_arg(CType *t);
ST_FUNC void gen_clear_cache(void);
ST_FUNC void gen_cvt_sxtw(void);
ST_FUNC void gen_cvt_csti(int t);
#endif

/* ------------ c67-gen.c ------------ */

/* ------------ pecccoff.c ------------ */

/* ------------ peccasm.c ------------ */
ST_FUNC void asm_instr(void);
ST_FUNC void asm_global_instr(void);
ST_FUNC int pecc_assemble(PECCState *s1, int do_preprocess);
#ifdef CONFIG_PECC_ASM
ST_FUNC int find_constraint(ASMOperand *operands, int nb_operands, const char *name, const char **pp);
ST_FUNC Sym* get_asm_sym(int name, Sym *csym);
ST_FUNC void asm_expr(PECCState *s1, ExprValue *pe);
ST_FUNC int asm_int_expr(PECCState *s1);
#if PTR_SIZE == 8
ST_FUNC void gen_expr64(ExprValue *pe);
#endif
/* ------------ x86-asm.c ------------ */
ST_FUNC void gen_expr32(ExprValue *pe);
ST_FUNC void asm_opcode(PECCState *s1, int opcode);
ST_FUNC int asm_parse_regvar(int t);
ST_FUNC void asm_compute_constraints(ASMOperand *operands, int nb_operands, int nb_outputs, const uint8_t *clobber_regs, int *pout_reg);
ST_FUNC void subst_asm_operand(CString *add_str, SValue *sv, int modifier);
ST_FUNC void asm_gen_code(ASMOperand *operands, int nb_operands, int nb_outputs, int is_output, uint8_t *clobber_regs, int out_reg);
ST_FUNC void asm_clobber(uint8_t *clobber_regs, const char *str);
#if defined PECC_TARGET_X86_64
ST_FUNC void asm_text_begin(void);
ST_FUNC void asm_short_fixups(void);
ST_FUNC void asm_pseudo_prefix(void);
struct VecForm;
ST_FUNC int vec_form(int i, struct VecForm *o); /* the vector assembler's table (x86-vec.c) */
ST_FUNC int vec_form_find(int evex, int map, int pp, int w, int opc, int dig, int mem);
#endif
#if defined PECC_TARGET_X86_64
/* pecc, OPTI_REGVARS */
ST_FUNC void rv_asm_scan(ASMOperand *operands, int nb_operands, int nb_outputs, const uint8_t *clobber_regs);
#endif
#endif

/* ------------ pecctools.c ----------------- */
#if 0 /* included in pecc.c */
ST_FUNC int pecc_tool_ar(PECCState *s, int argc, char **argv);
ST_FUNC int gen_makedeps(PECCState *s, const char *target, const char *filename);
#endif

/* ------------ peccopt.c ------------ */

/* the optimizations, each turned on and off by -f[no-]opt-<name> (OPTI_: x86-asm.c has OPT_ADDR) */
enum { OPTI_REGS, OPTI_ADDR, OPTI_LOOPS, OPTI_REGVARS, OPTI_INLINE, OPTI_STACKSHARE,
       OPTI_INDEX, OPTI_LEAFREGS, OPTI_INPLACE, OPTI_ROTATE,
       OPTI_NORETURN, OPTI_COLD, OPTI_SHORTJMP, OPTI_CHECKS, OPTI_INLCALLS, OPTI_INLVOID,
       OPTI_MERGE, OPTI_FPREGS, OPTI_INLLOCALS, OPTI_VECTOR, OPTI_IR, OPTI_IRINLINE, OPTI_IRVECTOR, OPTI_IRSPEC,
       OPTI_IRPROFILE, OPTI_IRSHORT, OPTI_IRLAYOUT, OPTI_IRREGS, OPTI_IRSEL, OPTI_IRVEX, OPTI_IRLOOPS,
       OPTI_IRSLP, OPTI_IRLEAF, OPTI_IRMEMV, OPTI_IRJTAB, OPTI_IRSTR, OPTI_IRSPLIT, OPTI_IRHINT, OPTI_IRGUESS, OPTI_IRRET, OPTI_IRORDER, OPTI_IRWRAP,
       OPTI_IRSINK, OPTI_IRDISPATCH, OPTI_IRRANGE, OPTI_IRJOIN, OPTI_IRBORROW, OPTI_IRCALLERS, OPTI_IRINDUCT, OPTI_IRRETURNS, OPTI_COUNT };
/* OPTI_IRJTAB: a switch made a table (x86_64-ir.c's xj_chain, peccgen.c's
   gcase_flat): this many values at least, this many of each 100 from the
   lowest to the highest, at most this far apart */
#define XJ_MIN 5
#define XJ_MIN_JUMP 8   /* (a table of jumps: fewer are compares, whose misprediction shows sooner than an indirect jump's after its table's load) */
#define XJ_DENSE 40
#define XJ_SPAN 1024

/* -fopt-profile=FILE (PECC-IR.md 9): a function's branches and
   the ranges run straight through, by offset in the function as the build
   without a profile made it (the text a branch profiler writes, as
   perf's branch records give it) */
typedef struct PfBranch { unsigned from, to; unsigned long long taken, missed; } PfBranch;   /* to ~0u: elsewhere */
typedef struct PfRange { unsigned s, e; unsigned long long n; } PfRange;
typedef struct PfFunc {
    char *name;
    int nb, ab, nr, ar;
    PfBranch *b;
    PfRange *r;
} PfFunc;
/* the profile's entry of function name, or NULL (no profile, nothing of it) */
ST_FUNC const PfFunc *pecc_profile_func(PECCState *s1, const char *name);
ST_FUNC void pecc_profile_free(PECCState *s1);

ST_FUNC int pecc_opt_option(PECCState *s1, const char *optarg);
/* inline: no unused-function warning in a one-file build before their first callers */
ST_INLN int pecc_opt_on(PECCState *s1, int opt);
ST_INLN int pecc_opt(PECCState *s1, int opt);
ST_FUNC void pecc_opt_begin_file(PECCState *s1);
/* a function that returns twice (setjmp ...): gcc's names */
ST_FUNC int pecc_opt_twice_name(int v);
/* OPTI_IR (x86_64-ir.c, PECC-IR.md): the function just generated, lifted and
   written again; ir_bad: something in it the IR must not take (inline asm,
   a local label's address, a call that returns twice); ir_rewritten: it
   was; ir_alloca: it calls alloca (the IR takes it, never inlines it);
   ir_noframe: written again without a frame (-fopt-irleaf: its CFI the
   entry's throughout); ir_wrap_pro: written with its frame set up only
   that many bytes in (-fopt-irwrap: the CFI the entry's before), and the
   return in [ir_wrap_r0, ir_wrap_r1) without one (0: none) */
#ifdef PECC_TARGET_X86_64
ST_FUNC int ir_function(Sym *sym, int rel_start, int dump);
ST_FUNC void ir_end_file(void);
/* OPTI_IRCALLERS (PECC-IR.md 8): a file made more than once. Making
   pass 1 records what every call of a static function passes; pass 2
   (and on) uses it in the callee and records again; 0 neither.
   ir_callers_end, after a making: whether another is needed (pass 1, or
   a fact some call no longer gives, its function's facts dropped) */
ST_FUNC void ir_callers_begin(int pass);
ST_FUNC int ir_callers_end(PECCState *s1);
#endif
ST_DATA int ir_bad, ir_rewritten, ir_alloca, ir_noframe, ir_wrap_pro, ir_wrap_r0, ir_wrap_r1;
/* OPTI_IR: the function's labels whose address is taken (an ELF symbol,
   s->c), each s->jind made their place in the code written again */
ST_DATA Sym **ir_lbls;
ST_DATA int ir_nlbls;
/* OPTI_IR: frame regions given to objects (peccgen.c's ir_frame_note) */
struct ir_region { int lo, hi; int scalar; /* scalar: no array or struct (ir_frame_scalar) */
                   Section *sec; /* ir_vols: the code's section */
                   int scope; /* ir_regions: the scope it lives in (ir_scope_up; -1: the whole function's,
                                 and it meets every other) */ };
ST_DATA struct ir_region *ir_regions;
ST_DATA int ir_nregions, ir_aregions;
ST_FUNC void ir_frame_note(int lo, int hi);
/* OPTI_IR (IR.22): the scopes of the function's objects, a tree: 0 the
   function's, a region of OPTI_STACKSHARE (a block, a loop) one of its own
   whose objects and temporaries none uses after it ends (ir_scope_ok[s]:
   it ended so; one that did not is its parent's). ir_scope_up[s] < s */
ST_DATA int *ir_scope_up;
ST_DATA unsigned char *ir_scope_ok;
ST_DATA int ir_nscopes, ir_ascopes, ir_scope;
ST_FUNC void ir_frame_scalar(int lo, CType *t);
ST_DATA unsigned char *ir_final;
ST_DATA int ir_nfinal;
ST_FUNC void ir_data_final(int sym);
ST_DATA struct ir_region *ir_keeps;
ST_DATA int ir_nkeeps, ir_akeeps;
ST_FUNC void ir_frame_keep(int lo, int hi);
ST_DATA struct ir_region *ir_vols;
ST_DATA int ir_nvols, ir_avols;
ST_FUNC void ir_vol_note(int lo, int hi);
/* OPTI_IR: the load at [lo, hi) reads a struct's member: its object is
   the bytes [address - off, address - off + size) (ir_obj_load) */
struct ir_obj { int lo, hi, off, size; Section *sec; };
ST_DATA struct ir_obj *ir_objs;
ST_DATA int ir_nobjs, ir_aobjs;
ST_FUNC void ir_obj_load(SValue *sv, int lo, int hi);
/* OPTI_IRBORROW: the function being made, of a .pc or .ph file: per
   general register, the restrict pointer parameter that arrives in it, as
   Personal C made it (PERSONALC.md 6: a borrow, 1, a const T *restrict;
   a borrow mut, 2, a T *restrict; 3 another pointer), 0 none (gfunc_prolog) */
ST_DATA unsigned char ir_pc_borrow[16];
/* OPTI_IR: the code [lo, hi) of a for loop under '#pragma omp simd
   reduction(+: ...)': the vectorizer may add its floating sums in any
   order (ir_simd_note) */
ST_DATA struct ir_region *ir_simds;
ST_DATA int ir_nsimds, ir_asimds;
ST_FUNC void ir_simd_note(int lo, int hi);
ST_FUNC void ir_notes_cut(Section *sec, int pos);
ST_FUNC void ir_notes_move(Section *from, Section *to, int base);
ST_FUNC void ir_notes_drop(Section *sec);
/* OPTI_IR: a lea at code offset at making disp(%rbp), the address of a
   declared local object's first byte (ir_lstart_note) */
struct ir_lstart { int at, disp; Section *sec; };
ST_DATA struct ir_lstart *ir_lstarts;
ST_DATA int ir_nlstarts, ir_alstarts;
ST_FUNC void ir_lstart_note(int at, int disp);
/* IR.18: a static function's use (unary), and whether one is called once (ir_called_once) */
ST_FUNC void ir_once_ref(int v);
ST_FUNC int ir_called_once(int v);
ST_FUNC int ir_may_recurse(int v);
struct ir_call { Section *sec; int end, nint, nsse, al, ret, noret, sym, scope, conv; unsigned imask, ymm; };
/* ir_call's conv: the callee is preserve_none's (imask: the general
   registers its arguments are in); the call is a musttail jump */
enum { IR_CONV_PN = 1, IR_CONV_TAIL = 2 };
ST_DATA struct ir_call *ir_calls;
ST_DATA int ir_ncalls, ir_acalls;
ST_FUNC void ir_call_note(int end, int nint, int nsse, int al, int ret, int sym);
ST_FUNC void ir_call_noret(void);
ST_FUNC void ir_call_conv(int end, int conv, unsigned imask);
/* the call just noted, ending at end, passes the arguments of the xmm
   registers of mask's bits 0-7 in ymm ones; its result is a vector in
   ymm0 (bit 8) or in xmm0 (bit 9) */
ST_FUNC void ir_call_ymm(int end, unsigned mask);
/* the call gfunc_call makes is a musttail one (a jump: peccgen.c's return) */
ST_DATA int gfunc_tail;
/* OPTI_IRHINT: a conditional jump ending at end whose condition
   __builtin_expect named: taken (1) or not taken (0) is the likely way */
struct ir_hint { Section *sec; int end, taken; };
ST_DATA struct ir_hint *ir_hints;
ST_DATA int ir_nhints, ir_ahints;
ST_FUNC void ir_hint_note(int end, int taken);
#ifdef PECC_REGVARS
/* OPTI_REGVARS: the pre-scan (pass 1) and pass 2 of a function */
enum { RV_OFF, RV_SCAN, RV_GEN };
ST_DATA int rv_state; /* RV_SCAN while peccgen.c reads a body without code */
ST_DATA unsigned rv_regmask; /* the registers of this function's register variables */
ST_FUNC void rv_scan_begin(Sym *func, int line);
ST_FUNC void rv_scan_end(void);
ST_FUNC void rv_decl(int v, CType *type, int r, AttributeDef *ad, int off);
ST_FUNC int rv_decl_reg(int v, CType *type, int r, AttributeDef *ad);
ST_FUNC void rv_decl_key(int v, int line, int t, int k1, int k2, int off);
ST_FUNC int rv_decl_reg_key(int v, int line, int t, int k1, int k2);
ST_FUNC void rv_use(Sym *s);
ST_FUNC void rv_addr(SValue *sv);
ST_FUNC void rv_addr_off(int off);
ST_FUNC void rv_store_to(SValue *sv);
ST_FUNC void rv_loop(int d);
ST_FUNC void rv_name(int v);
ST_FUNC void rv_no_regs(void);
ST_FUNC void rv_reserve(int reg);
ST_FUNC void rv_asm(int nregs);
/* OPTI_LEAFREGS: a call is generated; a local object that may make one */
ST_FUNC void rv_call(void);
ST_DATA int rv_nocall;
ST_FUNC void rv_decl_leaf(int v, CType *type, AttributeDef *ad, int align);
ST_FUNC Sym *rv_param(int i, int *reg);
ST_FUNC void rv_func_end(void);
ST_FUNC void rv_free(void);
/* peccpp.c, peccgen.c: the marks in a recorded body (file name, #pragma pack) */
ST_FUNC void tok_str_add_mark(TokenString *s, int k);
ST_FUNC void end_macro_to(TokenString *s);
ST_FUNC void rv_marker(int k);
/* x86_64-opt.c */
ST_FUNC int rv_target_regs(const unsigned char **regs);
ST_FUNC void rv_prolog(void);
ST_FUNC int rv_reg_of(SValue *sv);
ST_FUNC void gen_bit_move(int rd, int rs, int ll); /* x86_64-gen.c: __builtin_bit_cast */
ST_FUNC int gen_ovf(int op, int uns); /* x86_64-gen.c: the overflow builtins by the flags */
ST_DATA int rv_fpsave; /* peccopt.c: OPTI_FPREGS registers saved around calls */
ST_FUNC NORETURN void rv_no_memory(void);
ST_FUNC NORETURN void rv_error(const char *msg);
ST_FUNC unsigned rv_cfi(int *slots, int *at);
/* OPTI_INDEX (phase TO step 3): peccopt.c, the loop counters' ranges */
ST_FUNC void rv_for(int at);
ST_FUNC void rv_label(void);
ST_FUNC int rv_range(int reg, int *lo, int *hi);
/* peccpp.c */
ST_FUNC int tok_peek(int *t, CValue *cv, int n);
/* OPTI_NORETURN (peccpp.c): c ? x : f(...), the function's name or 0 */
ST_FUNC int tok_peek_cond_call(void);
/* x86_64-opt.c, OPTI_NORETURN, OPTI_COLD, OPTI_SHORTJMP */
ST_FUNC void opt_else_begin(int cold);
ST_FUNC void opt_else_end(int cold);
ST_FUNC void gsym_back(int t, int a);
/* x86_64-opt.c, OPTI_CHECKS */
ST_FUNC int opt_check_hold(void);
ST_FUNC void opt_check_add(void);
ST_FUNC int opt_check_known(void);
ST_FUNC void opt_check_label(void);
/* x86_64-opt.c */
ST_FUNC int gen_index_fold(CType *elem, int op);
ST_FUNC int gen_index_pending(CType *elem);
ST_FUNC int gen_field_pending(int offset, CType *elem);
ST_FUNC int rv_indir(void);
ST_FUNC void rv_unbase(SValue *v);
/* x86_64-opt.c, OPTI_LEAFREGS */
ST_FUNC int rv_target_leaf_regs(const unsigned char **regs);
ST_FUNC unsigned rv_target_leaf_mask(void);
ST_FUNC int rv_target_arrives(int off);
ST_FUNC void rv_target_leaf(unsigned mask);
ST_FUNC int rv_dwarf_reg(int reg);
/* OPTI_INPLACE: vstore(), inc(), vpop() */
ST_FUNC int opt_inplace_store(int r, SValue *v);
ST_FUNC int opt_inplace_inc(int c);
ST_FUNC void opt_inplace_pop(void);
#endif

/* ------------ peccdbg.c ------------ */

ST_FUNC void pecc_debug_new(PECCState *s);

ST_FUNC void pecc_debug_start(PECCState *s1);
ST_FUNC void pecc_debug_end(PECCState *s1);
ST_FUNC void pecc_debug_bincl(PECCState *s1);
ST_FUNC void pecc_debug_eincl(PECCState *s1);
ST_FUNC void pecc_debug_newfile(PECCState *s1);

ST_FUNC void pecc_debug_line(PECCState *s1);
ST_FUNC void pecc_add_debug_info(PECCState *s1, Sym *s, Sym *e);
ST_FUNC void pecc_debug_funcstart(PECCState *s1, Sym *sym);
ST_FUNC void pecc_debug_prolog_epilog(PECCState *s1, int value);
ST_FUNC void pecc_debug_funcend(PECCState *s1, int size);
#if defined PECC_TARGET_X86_64
ST_FUNC void pecc_debug_frame_cold(PECCState *s1, Section *s, int off, int size);
#endif
/* the IR (PECC-IR.md): a function's line program kept and written again */
ST_FUNC void pecc_debug_ir_begin(PECCState *s1);
ST_FUNC void pecc_debug_ir_end(PECCState *s1);
ST_FUNC void pecc_debug_ir_dead(PECCState *s1, int off, int w);
ST_FUNC void pecc_debug_ir_replay(PECCState *s1, int (*map)(int pc, void *u), void *u);
ST_FUNC void pecc_debug_extern_sym(PECCState *s1, Sym *sym, int sh_num, int sym_bind, int sym_type);
ST_FUNC void pecc_debug_typedef(PECCState *s1, Sym *sym);
ST_FUNC void pecc_debug_block(PECCState *s1, int open, int value);
ST_FUNC void pecc_debug_fix_forw(PECCState *s1, CType *t);

ST_FUNC void pecc_eh_frame_start(PECCState *s1);
ST_FUNC void pecc_eh_frame_end(PECCState *s1);
ST_FUNC void pecc_eh_frame_hdr(PECCState *s1, int final);
#define PECC_EH_FRAME 1

#define eh_frame_section        s1->eh_frame_section
#define eh_frame_hdr_section    s1->eh_frame_hdr_section
#define dwarf_info_section      s1->dwarf_info_section
#define dwarf_abbrev_section    s1->dwarf_abbrev_section
#define dwarf_line_section      s1->dwarf_line_section
#define dwarf_aranges_section   s1->dwarf_aranges_section
#define dwarf_str_section       s1->dwarf_str_section
#define dwarf_line_str_section  s1->dwarf_line_str_section

#define DWARF_MAX_128   ((8 * sizeof (int64_t) + 6) / 7)
#define dwarf_read_1(ln,end) \
        ((ln) < (end) ? *(ln)++ : 0)
#define dwarf_read_2(ln,end) \
        ((ln) + 1 < (end) ? read16le(((ln)+=2) - 2) : 0)
#define dwarf_read_4(ln,end) \
        ((ln) + 3 < (end) ? read32le(((ln)+=4) - 4) : 0)
#define dwarf_read_8(ln,end) \
        ((ln) + 7 < (end) ? read64le(((ln)+=8) - 8) : 0)
static inline uint64_t
dwarf_read_uleb128(unsigned char **ln, unsigned char *end)
{
    unsigned char *cp = *ln;
    uint64_t retval = 0;
    int i;
    for (i = 0; i < DWARF_MAX_128; i++) {
        uint64_t byte = dwarf_read_1(cp, end);
        retval |= (byte & 0x7f) << (i * 7);
        if ((byte & 0x80) == 0)
            break;
    }
    *ln = cp;
    return retval;
}
static inline int64_t
dwarf_read_sleb128(unsigned char **ln, unsigned char *end)
{
    unsigned char *cp = *ln;
    int64_t retval = 0;
    int i;
    for (i = 0; i < DWARF_MAX_128; i++) {
        uint64_t byte = dwarf_read_1(cp, end);
        retval |= (byte & 0x7f) << (i * 7);
        if ((byte & 0x80) == 0) {
            if ((byte & 0x40) && (i + 1) * 7 < 64)
                retval |= (uint64_t)-1LL << ((i + 1) * 7);
            break;
        }
    }
    *ln = cp;
    return retval;
}

/* the DWARF version of -g and -gdwarf */
# define DEFAULT_DWARF_VERSION 5

#if defined PECC_TARGET_X86_64
# define R_DATA_32DW R_X86_64_32
#else
# define R_DATA_32DW R_DATA_32
#endif

/********************************************************/
#undef ST_DATA
#if ONE_SOURCE
#define ST_DATA static
#else
#define ST_DATA
#endif
/********************************************************/

#define text_section        PECC_STATE_VAR(text_section)
#define data_section        PECC_STATE_VAR(data_section)
#define rodata_section      PECC_STATE_VAR(rodata_section)
#define bss_section         PECC_STATE_VAR(bss_section)
#define common_section      PECC_STATE_VAR(common_section)
#define cur_text_section    PECC_STATE_VAR(cur_text_section)
#define symtab_section      PECC_STATE_VAR(symtab_section)
#define gnu_ext             PECC_STATE_VAR(gnu_ext)
#define pecc_error_noabort   PECC_SET_STATE(_pecc_error_noabort)
#define pecc_error           PECC_SET_STATE(_pecc_error)
#define pecc_warning         PECC_SET_STATE(_pecc_warning)

#define total_idents        PECC_STATE_VAR(total_idents)
#define total_lines         PECC_STATE_VAR(total_lines)
#define total_bytes         PECC_STATE_VAR(total_bytes)

PUB_FUNC void pecc_enter_state(PECCState *s1);
PUB_FUNC void pecc_exit_state(PECCState *s1);

/* conditional warning depending on switch */
#define pecc_warning_c(sw) PECC_SET_STATE((\
    pecc_state->warn_num = offsetof(PECCState, sw) \
    - offsetof(PECCState, warn_none), _pecc_warning))

/********************************************************/
#endif /* _PECC_H */

#undef PECC_STATE_VAR
#undef PECC_SET_STATE

#ifdef USING_GLOBALS
# define PECC_STATE_VAR(sym) pecc_state->sym
# define PECC_SET_STATE(fn) fn
# undef USING_GLOBALS
# undef _pecc_error
#else
# define PECC_STATE_VAR(sym) s1->sym
# define PECC_SET_STATE(fn) (pecc_enter_state(s1),fn)
# define _pecc_error use_pecc_error_noabort
#endif
