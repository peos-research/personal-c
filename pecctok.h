/*********************************************************************/
/* keywords */
     DEF(TOK_IF, "if")
     DEF(TOK_ELSE, "else")
     DEF(TOK_WHILE, "while")
     DEF(TOK_FOR, "for")
     DEF(TOK_DO, "do")
     DEF(TOK_CONTINUE, "continue")
     DEF(TOK_BREAK, "break")
     DEF(TOK_RETURN, "return")
     DEF(TOK_GOTO, "goto")
     DEF(TOK_SWITCH, "switch")
     DEF(TOK_CASE, "case")
     DEF(TOK_DEFAULT, "default")
     DEF(TOK_ASM1, "asm")
     DEF(TOK_ASM2, "__asm")
     DEF(TOK_ASM3, "__asm__")

     DEF(TOK_EXTERN, "extern")
     DEF(TOK_STATIC, "static")
     DEF(TOK_UNSIGNED, "unsigned")
     DEF(TOK__Atomic, "_Atomic")
     DEF(TOK_CONST1, "const")
     DEF(TOK_CONST2, "__const") /* gcc keyword */
     DEF(TOK_CONST3, "__const__") /* gcc keyword */
     DEF(TOK_VOLATILE1, "volatile")
     DEF(TOK_VOLATILE2, "__volatile") /* gcc keyword */
     DEF(TOK_VOLATILE3, "__volatile__") /* gcc keyword */
     DEF(TOK_REGISTER, "register")
     DEF(TOK_SIGNED1, "signed")
     DEF(TOK_SIGNED2, "__signed") /* gcc keyword */
     DEF(TOK_SIGNED3, "__signed__") /* gcc keyword */
     DEF(TOK_AUTO, "auto")
     DEF(TOK_INLINE1, "inline")
     DEF(TOK_INLINE2, "__inline") /* gcc keyword */
     DEF(TOK_INLINE3, "__inline__") /* gcc keyword */
     DEF(TOK_RESTRICT1, "restrict")
     DEF(TOK_RESTRICT2, "__restrict")
     DEF(TOK_RESTRICT3, "__restrict__")
     DEF(TOK_EXTENSION, "__extension__") /* gcc keyword */
     DEF(TOK_THREAD_LOCAL, "_Thread_local") /* C11 thread-local storage */
     DEF(TOK___thread, "__thread") /* GCC thread-local storage extension */

     DEF(TOK_GENERIC, "_Generic")
     DEF(TOK_STATIC_ASSERT, "_Static_assert")

     DEF(TOK_VOID, "void")
     DEF(TOK_CHAR, "char")
     DEF(TOK_INT, "int")
     DEF(TOK_FLOAT, "float")
     DEF(TOK_DOUBLE, "double")
     DEF(TOK_BOOL, "_Bool")
     DEF(TOK_COMPLEX, "_Complex")
     DEF(TOK_SHORT, "short")
     DEF(TOK_LONG, "long")
     DEF(TOK_STRUCT, "struct")
     DEF(TOK_UNION, "union")
     DEF(TOK_TYPEDEF, "typedef")
     DEF(TOK_ENUM, "enum")
     DEF(TOK_SIZEOF, "sizeof")
     DEF(TOK_ATTRIBUTE1, "__attribute")
     DEF(TOK_ATTRIBUTE2, "__attribute__")
     DEF(TOK_ALIGNOF1, "__alignof")
     DEF(TOK_ALIGNOF2, "__alignof__")
     DEF(TOK_ALIGNOF3, "_Alignof")
     DEF(TOK_ALIGNAS, "_Alignas")
     DEF(TOK_TYPEOF1, "typeof")
     DEF(TOK_TYPEOF2, "__typeof")
     DEF(TOK_TYPEOF3, "__typeof__")
     DEF(TOK_LABEL, "__label__")
     DEF(TOK_BITINT, "_BitInt")
     DEF(TOK_INT128, "__int128")

/* C23's new keywords: identifiers before C23 (peccpp_new) */
     DEF(TOK_BOOL2, "bool")
     DEF(TOK_TRUE, "true")
     DEF(TOK_FALSE, "false")
     DEF(TOK_NULLPTR, "nullptr")
     DEF(TOK_CONSTEXPR, "constexpr")
     DEF(TOK_STATIC_ASSERT2, "static_assert")
     DEF(TOK_ALIGNAS2, "alignas")
     DEF(TOK_ALIGNOF4, "alignof")
     DEF(TOK_THREAD_LOCAL2, "thread_local")
     DEF(TOK_TYPEOF_UNQUAL, "typeof_unqual")

/*********************************************************************/
/* the following are not keywords. They are included to ease parsing */
/* preprocessor only */
     DEF(TOK_DEFINE, "define")
     DEF(TOK_INCLUDE, "include")
     DEF(TOK_INCLUDE_NEXT, "include_next")
     DEF(TOK_EMBED, "embed")
     DEF(TOK_IFDEF, "ifdef")
     DEF(TOK_IFNDEF, "ifndef")
     DEF(TOK_ELIF, "elif")
     DEF(TOK_ELIFDEF, "elifdef")
     DEF(TOK_ELIFNDEF, "elifndef")
     DEF(TOK_ENDIF, "endif")
     DEF(TOK_DEFINED, "defined")
     DEF(TOK_UNDEF, "undef")
     DEF(TOK_ERROR, "error")
     DEF(TOK_WARNING, "warning")
     DEF(TOK_LINE, "line")
     DEF(TOK_PRAGMA, "pragma")
     DEF(TOK___LINE__, "__LINE__")
     DEF(TOK___FILE__, "__FILE__")
     DEF(TOK___DATE__, "__DATE__")
     DEF(TOK___TIME__, "__TIME__")
     DEF(TOK___FUNCTION__, "__FUNCTION__")
     DEF(TOK___VA_ARGS__, "__VA_ARGS__")
     DEF(TOK___VA_OPT__, "__VA_OPT__")
     DEF(TOK___HAS_C_ATTRIBUTE, "__has_c_attribute")
     DEF(TOK___HAS_EMBED, "__has_embed")
     DEF(TOK___HAS_BUILTIN, "__has_builtin") /* pecc (gen_has_builtin) */
     DEF(TOK___HAS_ATTRIBUTE, "__has_attribute") /* pecc (gen_has_attribute) */
     DEF(TOK___COUNTER__, "__COUNTER__")
     DEF(TOK___HAS_INCLUDE, "__has_include")
     DEF(TOK___HAS_INCLUDE_NEXT, "__has_include_next")

/* special identifiers */
     DEF(TOK___FUNC__, "__func__")

/* special floating point values */
     DEF(TOK___NAN__, "__nan__")
     DEF(TOK___SNAN__, "__snan__")
     DEF(TOK___INF__, "__inf__")

/* attribute identifiers */
/* XXX: handle all tokens generically since speed is not critical */
     DEF(TOK_SECTION1, "section")
     DEF(TOK_SECTION2, "__section__")
     DEF(TOK_ALIGNED1, "aligned")
     DEF(TOK_ALIGNED2, "__aligned__")
     DEF(TOK_PACKED1, "packed")
     DEF(TOK_PACKED2, "__packed__")
     DEF(TOK_WEAK1, "weak")
     DEF(TOK_WEAK2, "__weak__")
     DEF(TOK_ALIAS1, "alias")
     DEF(TOK_ALIAS2, "__alias__")
     DEF(TOK_USED1, "used")
     DEF(TOK_USED2, "__used__")
     DEF(TOK_UNUSED1, "unused")
     DEF(TOK_UNUSED2, "__unused__")
     DEF(TOK_FORMAT1, "format")
     DEF(TOK_FORMAT2, "__format__")
     DEF(TOK_NODEBUG1, "nodebug")
     DEF(TOK_NODEBUG2, "__nodebug__")
     DEF(TOK_CDECL1, "cdecl")
     DEF(TOK_CDECL2, "__cdecl")
     DEF(TOK_CDECL3, "__cdecl__")
     DEF(TOK_STDCALL1, "stdcall")
     DEF(TOK_STDCALL2, "__stdcall")
     DEF(TOK_STDCALL3, "__stdcall__")
     DEF(TOK_FASTCALL1, "fastcall")
     DEF(TOK_FASTCALL2, "__fastcall")
     DEF(TOK_FASTCALL3, "__fastcall__")
     DEF(TOK_THISCALL1, "thiscall")
     DEF(TOK_THISCALL2, "__thiscall")
     DEF(TOK_THISCALL3, "__thiscall__")
     DEF(TOK_REGPARM1, "regparm")
     DEF(TOK_REGPARM2, "__regparm__")
     DEF(TOK_CLEANUP1, "cleanup")
     DEF(TOK_CLEANUP2, "__cleanup__")
     DEF(TOK_CONSTRUCTOR1, "constructor")
     DEF(TOK_CONSTRUCTOR2, "__constructor__")
     DEF(TOK_DESTRUCTOR1, "destructor")
     DEF(TOK_DESTRUCTOR2, "__destructor__")
     DEF(TOK_ALWAYS_INLINE1, "always_inline")
     DEF(TOK_ALWAYS_INLINE2, "__always_inline__")
     DEF(TOK_NOINLINE, "__noinline__")
     DEF(TOK_NOINLINE2, "noinline") /* pecc: OPTI_INLINE */
     DEF(TOK_NOCLONE1, "noclone")
     DEF(TOK_NOCLONE2, "__noclone__")
     DEF(TOK_NOIPA1, "noipa")
     DEF(TOK_NOIPA2, "__noipa__")
     DEF(TOK_PURE1, "pure")
     DEF(TOK_PURE2, "__pure__")

     DEF(TOK_MODE, "__mode__")
     DEF(TOK_MODE2, "mode")
     DEF(TOK_MODE_QI, "__QI__")
     DEF(TOK_MODE_DI, "__DI__")
     DEF(TOK_MODE_HI, "__HI__")
     DEF(TOK_MODE_SI, "__SI__")
     DEF(TOK_MODE_word, "__word__")

     DEF(TOK_DLLEXPORT, "dllexport")
     DEF(TOK_DLLIMPORT, "dllimport")
     DEF(TOK_NODECORATE, "nodecorate")
     DEF(TOK_NORETURN1, "noreturn")
     DEF(TOK_NORETURN2, "__noreturn__")
     DEF(TOK_NORETURN3, "_Noreturn")
     DEF(TOK_RETURNS_TWICE1, "returns_twice") /* pecc: OPTI_REGVARS */
     DEF(TOK_RETURNS_TWICE2, "__returns_twice__")
     DEF(TOK_NO_STACK_PROTECTOR1, "no_stack_protector") /* pecc: -fstack-protector */
     DEF(TOK_NO_STACK_PROTECTOR2, "__no_stack_protector__")
     DEF(TOK_STACK_PROTECT1, "stack_protect")
     DEF(TOK_STACK_PROTECT2, "__stack_protect__")
     DEF(TOK_VISIBILITY1, "visibility")
     DEF(TOK_VISIBILITY2, "__visibility__")
     DEF(TOK_FALLTHROUGH1, "fallthrough") /* pecc: a statement's, nothing to do */
     DEF(TOK_FALLTHROUGH2, "__fallthrough__")
     DEF(TOK_MUSTTAIL1, "musttail") /* pecc: a return statement's (clang's) */
     DEF(TOK_MUSTTAIL2, "__musttail__")
     DEF(TOK_PRESERVE_NONE1, "preserve_none") /* pecc: x86_64, clang's convention */
     DEF(TOK_PRESERVE_NONE2, "__preserve_none__")
     /* pecc, track pecc/vec (peccvec.c) */
     DEF(TOK_VECTOR_SIZE1, "vector_size")
     DEF(TOK_VECTOR_SIZE2, "__vector_size__")
     DEF(TOK_MAY_ALIAS1, "may_alias")
     DEF(TOK_MAY_ALIAS2, "__may_alias__")
     DEF(TOK_TARGET1, "target")
     DEF(TOK_TARGET2, "__target__")
     DEF(TOK_TARGET_CLONES1, "target_clones")
     DEF(TOK_TARGET_CLONES2, "__target_clones__")
     DEF(TOK_builtin_shufflevector, "__builtin_shufflevector")
     DEF(TOK_builtin_convertvector, "__builtin_convertvector")
     DEF(TOK_builtin_cpu_supports, "__builtin_cpu_supports")
     DEF(TOK_builtin_cpu_init, "__builtin_cpu_init")
     DEF(TOK___pecc_cpu_mask, "__pecc_cpu_mask")

     DEF(TOK_builtin_bit_cast, "__builtin_bit_cast")
     DEF(TOK_builtin_types_compatible_p, "__builtin_types_compatible_p")
     DEF(TOK_builtin_choose_expr, "__builtin_choose_expr")
     DEF(TOK_builtin_constant_p, "__builtin_constant_p")
     DEF(TOK_builtin_frame_address, "__builtin_frame_address")
     DEF(TOK_builtin_return_address, "__builtin_return_address")
     DEF(TOK_builtin_expect, "__builtin_expect")
     DEF(TOK_builtin_unreachable, "__builtin_unreachable")
     /* pecc: isnan, isinf and isfinite as comparisons (peccgen.c) */
     DEF(TOK_builtin_isnan, "__builtin_isnan")
     DEF(TOK_builtin_isinf, "__builtin_isinf")
     DEF(TOK_builtin_isfinite, "__builtin_isfinite")
     /* pecc: GCC's integer overflow builtins, in this order
        (peccgen.c's gen_overflow counts on it): the generic ones, their
        _p forms, then the typed ones, op by op, s and u, int, long, long
        long */
     DEF(TOK_builtin_add_overflow, "__builtin_add_overflow")
     DEF(TOK_builtin_sub_overflow, "__builtin_sub_overflow")
     DEF(TOK_builtin_mul_overflow, "__builtin_mul_overflow")
     DEF(TOK_builtin_add_overflow_p, "__builtin_add_overflow_p")
     DEF(TOK_builtin_sub_overflow_p, "__builtin_sub_overflow_p")
     DEF(TOK_builtin_mul_overflow_p, "__builtin_mul_overflow_p")
     DEF(TOK_builtin_sadd_overflow, "__builtin_sadd_overflow")
     DEF(TOK_builtin_saddl_overflow, "__builtin_saddl_overflow")
     DEF(TOK_builtin_saddll_overflow, "__builtin_saddll_overflow")
     DEF(TOK_builtin_uadd_overflow, "__builtin_uadd_overflow")
     DEF(TOK_builtin_uaddl_overflow, "__builtin_uaddl_overflow")
     DEF(TOK_builtin_uaddll_overflow, "__builtin_uaddll_overflow")
     DEF(TOK_builtin_ssub_overflow, "__builtin_ssub_overflow")
     DEF(TOK_builtin_ssubl_overflow, "__builtin_ssubl_overflow")
     DEF(TOK_builtin_ssubll_overflow, "__builtin_ssubll_overflow")
     DEF(TOK_builtin_usub_overflow, "__builtin_usub_overflow")
     DEF(TOK_builtin_usubl_overflow, "__builtin_usubl_overflow")
     DEF(TOK_builtin_usubll_overflow, "__builtin_usubll_overflow")
     DEF(TOK_builtin_smul_overflow, "__builtin_smul_overflow")
     DEF(TOK_builtin_smull_overflow, "__builtin_smull_overflow")
     DEF(TOK_builtin_smulll_overflow, "__builtin_smulll_overflow")
     DEF(TOK_builtin_umul_overflow, "__builtin_umul_overflow")
     DEF(TOK_builtin_umull_overflow, "__builtin_umull_overflow")
     DEF(TOK_builtin_umulll_overflow, "__builtin_umulll_overflow")
     /*DEF(TOK_builtin_va_list, "__builtin_va_list")*/
#if defined PECC_TARGET_X86_64
     DEF(TOK_builtin_va_arg_types, "__builtin_va_arg_types")
#elif defined PECC_TARGET_ARM64
     DEF(TOK_builtin_va_start, "__builtin_va_start")
     DEF(TOK_builtin_va_arg, "__builtin_va_arg")
#endif

/* atomic operations */
#define DEF_ATOMIC(ID) DEF(TOK_##__##ID, "__"#ID)
     DEF_ATOMIC(atomic_store)
     DEF_ATOMIC(atomic_load)
     DEF_ATOMIC(atomic_exchange)
     DEF_ATOMIC(atomic_compare_exchange)
     DEF_ATOMIC(atomic_fetch_add)
     DEF_ATOMIC(atomic_fetch_sub)
     DEF_ATOMIC(atomic_fetch_or)
     DEF_ATOMIC(atomic_fetch_xor)
     DEF_ATOMIC(atomic_fetch_and)
     DEF_ATOMIC(atomic_fetch_nand)
     DEF_ATOMIC(atomic_add_fetch)
     DEF_ATOMIC(atomic_sub_fetch)
     DEF_ATOMIC(atomic_or_fetch)
     DEF_ATOMIC(atomic_xor_fetch)
     DEF_ATOMIC(atomic_and_fetch)
     DEF_ATOMIC(atomic_nand_fetch)

/* pragma */
     DEF(TOK_pack, "pack")
     DEF(TOK_comment, "comment")
     DEF(TOK_lib, "lib")
     DEF(TOK_push_macro, "push_macro")
     DEF(TOK_pop_macro, "pop_macro")
     DEF(TOK_once, "once")
     DEF(TOK_option, "option")
     DEF(TOK_GCC, "GCC")

/* builtin functions or variables */
     DEF(TOK_memcpy, "memcpy")
     DEF(TOK_memmove, "memmove")
     DEF(TOK_memset, "memset")
     DEF(TOK___divdi3, "__divdi3")
     DEF(TOK___moddi3, "__moddi3")
     DEF(TOK___udivdi3, "__udivdi3")
     DEF(TOK___umoddi3, "__umoddi3")
     DEF(TOK___ashrdi3, "__ashrdi3")
     DEF(TOK___lshrdi3, "__lshrdi3")
     DEF(TOK___ashldi3, "__ashldi3")
     DEF(TOK___floatundisf, "__floatundisf")
     DEF(TOK___floatundidf, "__floatundidf")
     DEF(TOK___floatundixf, "__floatundixf")
     DEF(TOK___fixunsxfdi, "__fixunsxfdi")
     DEF(TOK___fixunssfdi, "__fixunssfdi")
     DEF(TOK___fixunsdfdi, "__fixunsdfdi")

#if defined PECC_TARGET_X86_64
     DEF(TOK___fixxfdi, "__fixxfdi")
     /* __int128 (libpecc1.c) */
     DEF(TOK___ashlti3, "__ashlti3")
     DEF(TOK___lshrti3, "__lshrti3")
     DEF(TOK___ashrti3, "__ashrti3")
     DEF(TOK___divti3, "__divti3")
     DEF(TOK___udivti3, "__udivti3")
     DEF(TOK___modti3, "__modti3")
     DEF(TOK___umodti3, "__umodti3")
     DEF(TOK___floattisf, "__floattisf")
     DEF(TOK___floattidf, "__floattidf")
     DEF(TOK___floatuntisf, "__floatuntisf")
     DEF(TOK___floatuntidf, "__floatuntidf")
     DEF(TOK___floattixf, "__floattixf")
     DEF(TOK___floatuntixf, "__floatuntixf")
     DEF(TOK___fixsfti, "__fixsfti")
     DEF(TOK___fixdfti, "__fixdfti")
     DEF(TOK___fixunssfti, "__fixunssfti")
     DEF(TOK___fixunsdfti, "__fixunsdfti")
     DEF(TOK___fixxfti, "__fixxfti")
     DEF(TOK___fixunsxfti, "__fixunsxfti")
#endif

     DEF(TOK_alloca, "alloca")
#if defined PECC_TARGET_X86_64
     DEF(TOK___stack_chk_fail, "__stack_chk_fail") /* pecc: -fstack-protector */
     DEF(TOK___stack_chk_guard, "__stack_chk_guard")
#endif

#ifdef PECC_TARGET_ARM64
     DEF(TOK___arm64_clear_cache, "__arm64_clear_cache")
#endif
#if defined PECC_TARGET_ARM64
     DEF(TOK___addtf3, "__addtf3")
     DEF(TOK___subtf3, "__subtf3")
     DEF(TOK___multf3, "__multf3")
     DEF(TOK___divtf3, "__divtf3")
     DEF(TOK___extendsftf2, "__extendsftf2")
     DEF(TOK___extenddftf2, "__extenddftf2")
     DEF(TOK___trunctfsf2, "__trunctfsf2")
     DEF(TOK___trunctfdf2, "__trunctfdf2")
     DEF(TOK___negtf2, "__negtf2")
     DEF(TOK___fixtfsi, "__fixtfsi")
     DEF(TOK___fixtfdi, "__fixtfdi")
     DEF(TOK___fixunstfsi, "__fixunstfsi")
     DEF(TOK___fixunstfdi, "__fixunstfdi")
     DEF(TOK___floatsitf, "__floatsitf")
     DEF(TOK___floatditf, "__floatditf")
     DEF(TOK___floatunsitf, "__floatunsitf")
     DEF(TOK___floatunditf, "__floatunditf")
     DEF(TOK___eqtf2, "__eqtf2")
     DEF(TOK___netf2, "__netf2")
     DEF(TOK___lttf2, "__lttf2")
     DEF(TOK___letf2, "__letf2")
     DEF(TOK___gttf2, "__gttf2")
     DEF(TOK___getf2, "__getf2")
#endif

/*********************************************************************/
/* Tiny Assembler */
#define DEF_ASM(x) DEF(TOK_ASM_ ## x, #x)
#define DEF_ASMDIR(x) DEF(TOK_ASMDIR_ ## x, "." #x)
#define TOK_ASM_int TOK_INT

#define TOK_ASMDIR_FIRST TOK_ASMDIR_byte
#define TOK_ASMDIR_LAST TOK_ASMDIR_section

 DEF_ASMDIR(byte)       /* must be first directive */
 DEF_ASMDIR(word)
 DEF_ASMDIR(align)
 DEF_ASMDIR(balign)
 DEF_ASMDIR(p2align)
 DEF_ASMDIR(set)
 DEF_ASMDIR(skip)
 DEF_ASMDIR(space)
 DEF_ASMDIR(string)
 DEF_ASMDIR(asciz)
 DEF_ASMDIR(ascii)
 DEF_ASMDIR(file)
 DEF_ASMDIR(globl)
 DEF_ASMDIR(global)
 DEF_ASMDIR(weak)
 DEF_ASMDIR(hidden)
 DEF_ASMDIR(ident)
 DEF_ASMDIR(size)
 DEF_ASMDIR(type)
 DEF_ASMDIR(text)
 DEF_ASMDIR(data)
 DEF_ASMDIR(bss)
 DEF_ASMDIR(previous)
 DEF_ASMDIR(pushsection)
 DEF_ASMDIR(popsection)
 DEF_ASMDIR(fill)
 DEF_ASMDIR(rept)
 DEF_ASMDIR(endr)
 DEF_ASMDIR(org)
 DEF_ASMDIR(quad)
#if PTR_SIZE == 4
#else
 DEF_ASMDIR(code64)
#endif
 DEF_ASMDIR(short)
 DEF_ASMDIR(long)
 DEF_ASMDIR(int)
 DEF_ASMDIR(symver)
 DEF_ASMDIR(reloc)
 DEF_ASMDIR(incbin)
 DEF_ASMDIR(section)    /* must be last directive */

#if defined PECC_TARGET_X86_64
#include "x86-tok.h"
#endif

#if defined PECC_TARGET_ARM64
#include "arm64-tok.h"
#endif
