#ifndef LIBPECC_H
#define LIBPECC_H

/* The compiler's interface to its driver (pecc.c): a compilation's state,
   its options and paths, the files it compiles and links, its output. */

#ifndef LIBPECCAPI
# define LIBPECCAPI
#endif

typedef struct PECCState PECCState;

/* create a new PECC compilation context */
LIBPECCAPI PECCState *pecc_new(void);

/* free a PECC compilation context */
LIBPECCAPI void pecc_delete(PECCState *s);

/* set CONFIG_PECCDIR at runtime */
LIBPECCAPI void pecc_set_lib_path(PECCState *s, const char *path);

/* set options as from command line (multiple supported) */
LIBPECCAPI int pecc_set_options(PECCState *s, const char *str);

/*****************************/
/* preprocessor */

/* add include path */
LIBPECCAPI int pecc_add_include_path(PECCState *s, const char *pathname);

/* add in system include path */
LIBPECCAPI int pecc_add_sysinclude_path(PECCState *s, const char *pathname);

/* define preprocessor symbol 'sym'. value can be NULL, sym can be "sym=val" */
LIBPECCAPI void pecc_define_symbol(PECCState *s, const char *sym, const char *value);

/* undefine preprocess symbol 'sym' */
LIBPECCAPI void pecc_undefine_symbol(PECCState *s, const char *sym);

/*****************************/
/* compiling */

/* add a file (C file, dll, object, library, ld script). Return -1 if error. */
LIBPECCAPI int pecc_add_file(PECCState *s, const char *filename);

/*****************************/
/* linking commands */

/* set output type. MUST BE CALLED before any compilation */
LIBPECCAPI int pecc_set_output_type(PECCState *s, int output_type);
#define PECC_OUTPUT_EXE      2 /* executable file */
#define PECC_OUTPUT_DLL      4 /* dynamic library */
#define PECC_OUTPUT_OBJ      3 /* object file */
#define PECC_OUTPUT_PREPROCESS 5 /* only preprocess */

/* equivalent to -Lpath option */
LIBPECCAPI int pecc_add_library_path(PECCState *s, const char *pathname);

/* the library name is the same as the argument of the '-l' option */
LIBPECCAPI int pecc_add_library(PECCState *s, const char *libraryname);

/* output an executable, library or object file */
LIBPECCAPI int pecc_output_file(PECCState *s, const char *filename);

#endif
