/*  peccdefs.h

    Nothing is defined before this file except target machine, target os
    and the few things related to option settings in peccpp.c:pecc_predefs().

    This file is either included at runtime as is, or converted and
    included as C-strings at compile-time (depending on CONFIG_PECC_PREDEFS).

    Note that line indent matters:

    - in lines starting at column 1, platform macros are replaced by
      corresponding PECC target compile-time macros.  See c2str.c for
      the list of platform macros supported in lines starting at column 1.

    - only lines indented >= 4 are actually included into the executable,
      check peccdefs_.h.
*/

#if __SIZEOF_POINTER__ == 4
    /* 32bit systems. */
    #define __SIZE_TYPE__ unsigned int
    #define __PTRDIFF_TYPE__ int
    #define __ILP32__ 1
    #define __INT64_TYPE__ long long
#else
    /* 64bit systems. */
    #define __SIZE_TYPE__ unsigned long
    #define __PTRDIFF_TYPE__ long
    #define __LP64__ 1
    #define __INT64_TYPE__ long
#endif
    #define __SIZEOF_INT__ 4
    #define __INT_MAX__ 0x7fffffff
#if __SIZEOF_LONG__ == 4
    #define __LONG_MAX__ 0x7fffffffL
#else
    #define __LONG_MAX__ 0x7fffffffffffffffL
#endif
    #define __SIZEOF_LONG_LONG__ 8
    #define __LONG_LONG_MAX__ 0x7fffffffffffffffLL
    #define __CHAR_BIT__ 8
    #define __ORDER_LITTLE_ENDIAN__ 1234
    #define __ORDER_BIG_ENDIAN__ 4321
    #define __BYTE_ORDER__ __ORDER_LITTLE_ENDIAN__
    #define __WCHAR_TYPE__ int
    #define __WINT_TYPE__ unsigned int
    /* the memory orders of the __atomic_* builtins, as gcc and clang
       predefine them (stdatomic.h's memory_order has the same values) */
    #define __ATOMIC_RELAXED 0
    #define __ATOMIC_CONSUME 1
    #define __ATOMIC_ACQUIRE 2
    #define __ATOMIC_RELEASE 3
    #define __ATOMIC_ACQ_REL 4
    #define __ATOMIC_SEQ_CST 5

    #if __STDC_VERSION__ >= 201112L
    # define __STDC_NO_ATOMICS__ 1
    # define __STDC_NO_COMPLEX__ 1
    # define __STDC_NO_THREADS__ 1
    # define __STDC_UTF_16__ 1
    # define __STDC_UTF_32__ 1
    #endif

    /* Some derived integer types needed to get stdint.h to compile correctly on some platforms */
    #define __UINTPTR_TYPE__ unsigned __PTRDIFF_TYPE__
    #define __INTPTR_TYPE__ __PTRDIFF_TYPE__
    #define __INT32_TYPE__ int

    /* glibc defines. We do not support __USER_NAME_PREFIX__ */
    #define __REDIRECT(name, proto, alias) name proto __asm__ (#alias)
    #define __REDIRECT_NTH(name, proto, alias) name proto __asm__ (#alias) __THROW
    #define __REDIRECT_NTHNL(name, proto, alias) name proto __asm__ (#alias) __THROWNL

    /* not implemented */
    #define  __PRETTY_FUNCTION__ __FUNCTION__
    /* __builtin_sqrt, __builtin_sqrtf, __builtin_fabs, __builtin_fabsf are
       instructions (math_call); headers that made them inline assembly for
       an older pecc test this */
    #define __PECC_BUILTIN_MATH 1
    #define __has_feature(x) 0
    /* C23 Keywords */
    #define _Nonnull
    #define _Nullable
    #define _Nullable_result
    #define _Null_unspecified

    /* skip __builtin... with -E */
    #ifndef __PECC_PP__

    #define __builtin_offsetof(type, field) ((__SIZE_TYPE__)&((type*)0)->field)
    /* pecc: these are their instructions where the target has them
       (peccgen.c's math_call), else calls of the C library's */
    #define __BUILTIN_MATH(name) \
        double __builtin_##name(double) __asm__(#name); \
        float __builtin_##name##f(float) __asm__(#name "f");
    __BUILTIN_MATH(sqrt) __BUILTIN_MATH(fabs) __BUILTIN_MATH(floor) __BUILTIN_MATH(ceil)
    __BUILTIN_MATH(trunc) __BUILTIN_MATH(round) __BUILTIN_MATH(rint) __BUILTIN_MATH(nearbyint)
    #undef __BUILTIN_MATH
    #define __BUILTIN_MATH2(name) \
        double __builtin_##name(double, double) __asm__(#name); \
        float __builtin_##name##f(float, float) __asm__(#name "f");
    __BUILTIN_MATH2(copysign) __BUILTIN_MATH2(fmin) __BUILTIN_MATH2(fmax)
    #undef __BUILTIN_MATH2
    double __builtin_fma(double, double, double) __asm__("fma");
    float __builtin_fmaf(float, float, float) __asm__("fmaf");
    long __builtin_lrint(double) __asm__("lrint");
    long __builtin_lrintf(float) __asm__("lrintf");
    long long __builtin_llrint(double) __asm__("llrint");
    long long __builtin_llrintf(float) __asm__("llrintf");
    #define __builtin_extract_return_addr(x) x

    /* gcc's __atomic_*_n builtins and fences on pecc's generic __atomic_*
       ones (a call of libpecc1 each): pointer and value worked out once,
       the result unqualified (the pointer may be to const or volatile).
       stdatomic.h and the tree's toolchain/pecc.h take these names too. */
    #define __atomic_load_n(ptr, order) \
        ({ __typeof__((void)0, *(ptr)) __pecc_lv; \
           __atomic_load((ptr), &__pecc_lv, (order)); __pecc_lv; })
    #define __atomic_store_n(ptr, val, order) \
        ({ __typeof__(ptr) __pecc_sp = (ptr); \
           __typeof__((void)0, *__pecc_sp) __pecc_sv = (val); \
           __atomic_store(__pecc_sp, &__pecc_sv, (order)); })
    #define __atomic_exchange_n(ptr, val, order) \
        ({ __typeof__(ptr) __pecc_xp = (ptr); \
           __typeof__((void)0, *__pecc_xp) __pecc_xv = (val), __pecc_xo; \
           __atomic_exchange(__pecc_xp, &__pecc_xv, &__pecc_xo, (order)); __pecc_xo; })
    #define __atomic_compare_exchange_n(ptr, expected, desired, weak, success, failure) \
        ({ __typeof__(ptr) __pecc_cp = (ptr); \
           __typeof__((void)0, *__pecc_cp) __pecc_cd = (desired); \
           __atomic_compare_exchange(__pecc_cp, (expected), &__pecc_cd, (weak), (success), (failure)); })
#if defined __x86_64__
    #define __atomic_thread_fence(order) \
        do { if ((order) == __ATOMIC_SEQ_CST) __asm__ __volatile__("mfence" ::: "memory"); \
             else __asm__ __volatile__("" ::: "memory"); } while (0)
#elif defined __aarch64__
    #define __atomic_thread_fence(order) \
        do { if ((order) != __ATOMIC_RELAXED) __asm__ __volatile__("dmb ish" ::: "memory"); } while (0)
#endif
    #define __atomic_signal_fence(order) __asm__ __volatile__("" ::: "memory")

#if defined __x86_64__
    /* __int128 (a pair of 64-bit registers, peccgen.c's gen_opq) */
    #define __SIZEOF_INT128__ 16
    typedef __int128 __int128_t;
    typedef unsigned __int128 __uint128_t;
#else
    /* GCC's __uint128_t appears in some Linux/OSX header files.
       Just make it some type with same size and alignment. */
    struct __uint128__ { char x[16]; } __attribute((__aligned__(16)));
    #define __int128_t struct __uint128__
    #define __uint128_t struct __uint128__
#endif

    /* __builtin_va_list */
#if defined __x86_64__
    /* GCC compatible definition of va_list. */
    /* This should be in sync with the declaration in our lib/va_list.c */
    typedef struct {
        unsigned gp_offset, fp_offset;
        union {
            unsigned overflow_offset;
            char *overflow_arg_area;
        };
        char *reg_save_area;
    } __builtin_va_list[1];

    void *__va_arg(__builtin_va_list ap, int arg_type, int size, int align);
    void *__va_arg_mixed(__builtin_va_list ap, int arg_type, int size, void *tmp);
    #define __builtin_va_start(ap, ...) \
       (*(ap) = *(__builtin_va_list)((char*)__builtin_frame_address(0) - 24))
    /* (a struct in a general and an xmm register, types 3 and 4, is put
       together in a compound literal of its type) */
    #define __builtin_va_arg(ap, t)   \
       (*(t *)__builtin_choose_expr(__builtin_va_arg_types(t) == 3 || __builtin_va_arg_types(t) == 4, \
           __va_arg_mixed(ap, __builtin_va_arg_types(t), sizeof(t), &(t){}), \
           __va_arg(ap, __builtin_va_arg_types(t), sizeof(t), __alignof__(t))))
    #define __builtin_va_copy(dest, src) (*(dest) = *(src))


#elif defined __aarch64__
    typedef struct {
        void *__stack, *__gr_top, *__vr_top;
        int   __gr_offs, __vr_offs;
    } __builtin_va_list;

#else
    #error "pecc's targets: x86_64, arm64"
#endif
    #define __builtin_va_end(ap) (void)(ap)
    #ifndef __builtin_va_copy
    # define __builtin_va_copy(dest, src) (dest) = (src)
    #endif

    /* PECC BUILTINS */
    #ifdef __leading_underscore
    # define __RENAME(X) __asm__("_"X)
    #else
    # define __RENAME(X) __asm__(X)
    #endif

    #define __BUILTIN(ret,name,params) ret __builtin_##name params __RENAME(#name);

    __BUILTIN(void*, memcpy, (void *, const void*, __SIZE_TYPE__))
    __BUILTIN(void*, memmove, (void *, const void*, __SIZE_TYPE__))
    __BUILTIN(void*, memset, (void *, int, __SIZE_TYPE__))
    __BUILTIN(int, memcmp, (const void *, const void*, __SIZE_TYPE__))
    __BUILTIN(__SIZE_TYPE__, strlen, (const char *))
    __BUILTIN(char*, strcpy, (char *, const char *))
    __BUILTIN(char*, strncpy, (char *, const char*, __SIZE_TYPE__))
    __BUILTIN(int, strcmp, (const char*, const char*))
    __BUILTIN(int, strncmp, (const char*, const char*, __SIZE_TYPE__))
    __BUILTIN(char*, strcat, (char*, const char*))
    __BUILTIN(char*, strncat, (char*, const char*, __SIZE_TYPE__))
    __BUILTIN(char*, strchr, (const char*, int))
    __BUILTIN(char*, strrchr, (const char*, int))
    __BUILTIN(char*, strdup, (const char*))
    __BUILTIN(void*, malloc, (__SIZE_TYPE__))
    __BUILTIN(void*, realloc, (void *, __SIZE_TYPE__))
    __BUILTIN(void*, calloc, (__SIZE_TYPE__, __SIZE_TYPE__))
    __BUILTIN(void*, memalign, (__SIZE_TYPE__, __SIZE_TYPE__))
    __BUILTIN(void, free, (void*))
    __BUILTIN(void*, alloca, (__SIZE_TYPE__))
    void *alloca(__SIZE_TYPE__);
    __BUILTIN(void, abort, (void))
    #undef __BUILTIN
    #undef __RENAME

    #define __BUILTIN_EXTERN(name,u) 		\
        int __builtin_##name(u int);		\
        int __builtin_##name##l(u long);	\
        int __builtin_##name##ll(u long long);
    __BUILTIN_EXTERN(ffs,)
    __BUILTIN_EXTERN(clz, unsigned)
    __BUILTIN_EXTERN(ctz, unsigned)
    __BUILTIN_EXTERN(clrsb,)
    __BUILTIN_EXTERN(popcount, unsigned)
    __BUILTIN_EXTERN(parity, unsigned)
    #undef __BUILTIN_EXTERN
    /* pecc: instructions on every target (math_call) */
    unsigned short __builtin_bswap16(unsigned short);
    unsigned int __builtin_bswap32(unsigned int);
    unsigned __INT64_TYPE__ __builtin_bswap64(unsigned __INT64_TYPE__);

    #endif /* ndef __PECC_PP__ */
