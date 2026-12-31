/* PECC built to run on Linux: the pecc make builds, and the
 * test suite's. The target is the machine it runs on unless the build names
 * another on the command line (-DPECC_TARGET_ARM64=1 -DCONFIG_TRIPLET=...,
 * and the paths of that target's C library). pecc's own files ({B}: its
 * headers, libpecc1.a, pcrt.a) are ../lib/pecc beside the directory of the
 * running pecc (CONFIG_PECC_LIBDIR_EXE, /proc/self/exe); -B DIR names
 * another. */

#ifndef PECC_VERSION
#define PECC_VERSION "1"
#endif

#if !(PECC_TARGET_X86_64 || PECC_TARGET_ARM64)
#if defined __aarch64__
#define PECC_TARGET_ARM64 1
#define CONFIG_TRIPLET "aarch64-linux-gnu"
#else
#define PECC_TARGET_X86_64 1
#define CONFIG_TRIPLET "x86_64-linux-gnu"
#endif
#endif

/* the host's compiler family (tests/pecctest.c leaves out what clang does
   differently); pecc counts as gcc */
#ifndef CC_NAME
#if defined __clang__
#define CC_NAME CC_clang
#else
#define CC_NAME CC_gcc
#endif
#endif

/* how much of the stack nested source may take (stack_check): a level takes
   more of it on arm64, and a program's is 8 MiB on Linux */
#if defined __aarch64__
#define STACK_ROOM (2 * 1024 * 1024)
#endif

#define CONFIG_PECC_LIBDIR_EXE 1
/* the predefined macros (include/peccdefs.h) compiled in, as peccdefs_.h */
#define CONFIG_PECC_PREDEFS 1
