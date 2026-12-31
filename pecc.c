/* pecc, the driver: the command line, then libpecc.c does the work (a .pc
   and --to-c through Personal C's front, peccpc.c) */
#ifndef ONE_SOURCE
# define ONE_SOURCE 1
#endif

#include "pecc.h"
#if ONE_SOURCE
# include "libpecc.c"
#endif
#include "pecctools.c"

static const char help[] =
    "PECC "PECC_VERSION", the Personal C compiler\n"
    "Usage: pecc [options...] [-o outfile] [-c] infile(s)...\n"
    "       pecc --to-c [options...] FILE.pc|FILE.ph|FILE.i [-o outfile]\n"
    "General options:\n"
    "  -c           compile only - generate an object file\n"
    "  --to-c       write a .pc as plain C23, a .ph as a .h (-o, else stdout)\n"
    "  -o outfile   set output filename\n"
    "  -fflag       set or reset (with 'no-' prefix) 'flag' (see pecc -hh)\n"
    "  -Wwarning    set or reset (with 'no-' prefix) 'warning' (see pecc -hh)\n"
    "  -w           disable all warnings\n"
    "  -v --version show version\n"
    "  -vv          show search paths or loaded files\n"
    "  -h -hh       show this, show more help\n"
    "  -bench       show compilation statistics\n"
    "  -            use stdin pipe as infile\n"
    "  @listfile    read arguments from listfile\n"
    "Preprocessor options:\n"
    "  -Idir        add include path 'dir'\n"
    "  -Dsym[=val]  define 'sym' with value 'val'\n"
    "  -Usym        undefine 'sym'\n"
    "  -E           preprocess only\n"
    "  -nostdinc    do not use standard system include paths\n"
    "Linker options:\n"
    "  -Ldir        add library path 'dir'\n"
    "  -llib        link with dynamic or static library 'lib'\n"
    "  -nostdlib    do not link with standard crt and libraries\n"
    "  -r           generate (relocatable) object file\n"
    "  -rdynamic    export all global symbols to dynamic linker\n"
    "  -shared      generate a shared library/dll\n"
    "  -soname      set name for shared library to be used at runtime\n"
    "  -Wl,-opt[=val]  set linker option (see pecc -hh)\n"
    "Debugger options:\n"
    "  -g           generate DWARF debug info (version 5)\n"
    "  -gdwarf[-x]  generate DWARF debug info of version x\n"
    "Misc. options:\n"
    "  -std=version define __STDC_VERSION__ according to version (c11/gnu11)\n"
    "  -x[c|a|b|n|pc] specify type of the next infile (C,ASM,BIN,NONE,Personal C)\n"
    "  -Bdir        set pecc's private include/library dir\n"
    "  -M[M]D       generate make dependency file [ignore system files]\n"
    "  -M[M]        as above but no other output\n"
    "  -MF file     specify dependency file name\n"
    "  -MT target   specify the dependency file's target\n"
    "Tools:\n"
    "  create library  : pecc -ar [crstvx] lib [files]\n"
    "Personal C:\n"
    "  pecc -c FILE.pc  checks, lowers and compiles it in one process\n"
    "  pecc --to-c FILE.pc -o FILE.c, pecc --to-c FILE.ph -o FILE.h  as plain C\n"
    "  pecc --to-c FILE.i  a .pc preprocessed already (pecc -E FILE.pc)\n"
    ;

static const char help2[] =
    "PECC "PECC_VERSION" - More Options\n"
    "Special options:\n"
    "  -P -P1                        with -E: no/alternative #line output\n"
    "  -dD -dM                       with -E: output #define directives\n"
    "  -pthread                      same as -D_REENTRANT and -lpthread\n"
    "  -On                           for n > 0: -D__OPTIMIZE__ and the -fopt- of level n or below\n"
    "  -Wp,-opt                      same as -opt\n"
    "  -include file                 include 'file' above each input file\n"
    "  -nostdlib                     do not link with standard crt/libs\n"
    "  -isystem dir                  add 'dir' to system include path\n"
    "  -idirafter dir                add 'dir' to the include path after the system ones\n"
    "  -static                       link to static libraries (not recommended)\n"
    "  -dumpversion                  print version\n"
    "  -print-search-dirs            print search paths\n"
    "  -dt                           with -E: auto-define 'test_...' macros\n"
    "Ignored options:\n"
    "  -arch -C --param -pedantic -pipe -s -traditional\n"
    "-W[no-]... warnings:\n"
    "  all                           turn on some (*) warnings\n"
    "  error[=warning]               stop after warning (any or specified)\n"
    "  write-strings                 strings are const\n"
    "  unsupported                   warn about ignored options, pragmas, etc.\n"
    "  implicit-function-declaration warn for missing prototype (*)\n"
    "  discarded-qualifiers          warn when const is dropped (*)\n"
    "-f[no-]... flags:\n"
    "  unsigned-char                 default char is unsigned\n"
    "  signed-char                   default char is signed\n"
    "  common                        use common section instead of bss\n"
    "  leading-underscore            decorate extern symbols\n"
    "  ms-extensions                 allow anonymous struct in struct\n"
    "  dollars-in-identifiers        allow '$' in C symbols\n"
    "  reverse-funcargs              evaluate function arguments right to left\n"
    "  gnu89-inline                  'extern inline' is like 'static inline'\n"
    "  asynchronous-unwind-tables    create eh_frame section [on]\n"
    "  function-sections             each function in a section .text.NAME\n"
    "  data-sections                 each object in .data.NAME, .bss.NAME, ...\n"
    "-f[no-]opt-... optimizations, one on or off at any -O:\n"
    "  -O1: opt-regs opt-addr opt-loops opt-regvars opt-stackshare opt-index\n"
    "       opt-leafregs opt-inplace opt-rotate opt-noreturn opt-cold\n"
    "       opt-shortjmp opt-checks opt-merge\n"
    "  -O2: those and opt-inline opt-inlinecalls opt-inlinevoid\n"
    "  opt-limit=N                   only the first N decisions of each file\n"
    "  opt-trace                     print each decision to stderr\n"
    "-m... target specific options:\n"
    "  ms-bitfields                  use MSVC bitfield layout\n"
#ifdef PECC_TARGET_X86_64
    "  no-sse                        disable floats on x86_64\n"
#endif
    "-Wl,... linker options:\n"
    "  -nostdlib                     do not search standard library paths\n"
    "  -[no-]whole-archive           load lib(s) fully/only as needed\n"
    "  -export-all-symbols           same as -rdynamic\n"
    "  -export-dynamic               same as -rdynamic\n"
    "  -image-base= -Ttext=          set base address of executable\n"
    "  -section-alignment=           set section alignment in executable\n"
    "  -rpath=                       set dynamic library search path\n"
    "  -enable-new-dtags             set DT_RUNPATH instead of DT_RPATH\n"
    "  -soname=                      set DT_SONAME elf tag\n"
    "  -Ipath, -dynamic-linker=path  set ELF interpreter to path\n"
    "  -Bsymbolic                    set DT_SYMBOLIC elf tag\n"
    "  -oformat=[elf32/64-* binary]  set executable output format\n"
    "  -init= -fini= -Map= -as-needed -O -z= (ignored)\n"
    "Predefined macros:\n"
    "  pecc -E -dM - < /dev/null\n"
    "See also the manual for more details.\n"
    ;

static const char version[] =
    "pecc version "PECC_VERSION
#ifdef PECC_GITHASH
    " "PECC_GITHASH
#endif
    " ("
#if defined PECC_TARGET_X86_64
        "x86_64"
#elif defined PECC_TARGET_ARM64
        "AArch64"
#endif
        " Linux"
    ")\n"
    ;

static void print_dirs(const char *msg, char **paths, int nb_paths)
{
    int i;
    printf("%s:\n%s", msg, nb_paths ? "" : "  -\n");
    for (i = 0; i < nb_paths; i++)
        printf("  %s\n", paths[i]);
}

static void print_search_dirs(PECCState *s)
{
    printf("install: %s\n", s->pecc_lib_path);
    /* print_dirs("programs", NULL, 0); */
    print_dirs("include", s->sysinclude_paths, s->nb_sysinclude_paths);
    print_dirs("libraries", s->library_paths, s->nb_library_paths);
    printf("libpecc1:\n  %s/%s\n", s->library_paths[0], CONFIG_PECC_CROSSPREFIX PECC_LIBPECC1);
#ifdef PECC_TARGET_UNIX
    print_dirs("crt", s->crt_paths, s->nb_crt_paths);
    printf("elfinterp:\n  %s\n",  s->elfint);
#endif
}

static void set_environment(PECCState *s)
{
    char * path;

    path = getenv("C_INCLUDE_PATH");
    if (path != NULL) {
        pecc_add_sysinclude_path(s, path);
    }
    path = getenv("CPATH");
    if (path != NULL) {
        pecc_add_include_path(s, path);
    }
    path = getenv("LIBRARY_PATH");
    if (path != NULL) {
        pecc_add_library_path(s, path);
    }
}

static char *default_outputfile(PECCState *s, const char *first_file)
{
    char buf[1024];
    char *ext;
    const char *name = "a";

    if (first_file && strcmp(first_file, "-"))
        name = pecc_basename(first_file);
    if (strlen(name) + 4 >= sizeof buf)
        name = "a";
    strcpy(buf, name);
    ext = pecc_fileextension(buf);
    if ((s->just_deps || s->output_type == PECC_OUTPUT_OBJ) && !s->option_r && *ext)
        strcpy(ext, ".o");
    else
        strcpy(buf, "a.out");
    return pecc_strdup(buf);
}

/* --to-c's file without -o (the dependency file's target): FILE.c, FILE.h */
static char *to_c_outputfile(const char *in)
{
    char buf[1024];
    const char *name = pecc_basename(in);
    char *ext;

    if (strlen(name) + 3 >= sizeof buf || !strcmp(in, "-"))
        name = "a.pc";
    strcpy(buf, name);
    ext = pecc_fileextension(buf);
    strcpy(ext, strcmp(ext, ".ph") ? ".c" : ".h");
    return pecc_strdup(buf);
}

#ifdef CONFIG_PECC_LIBDIR_EXE
/* {B}: ../lib/pecc from the directory of the running pecc (Linux) */
static void set_lib_path_exe(PECCState *s)
{
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 16);
    if (n <= 0)
        return;
    buf[n] = 0;
    char *slash = strrchr(buf, '/');
    if (!slash)
        return;
    strcpy(slash, "/../lib/pecc");
    pecc_set_lib_path(s, buf);
}
#endif

static unsigned getclock_ms(void)
{
    struct timespec ts;
    timespec_get(&ts, TIME_UTC);
    return ts.tv_sec*1000 + (ts.tv_nsec+500000)/1000000;
}

#ifdef PECC_TARGET_X86_64
/* OPTI_IRCALLERS: a file compiled here (C or Personal C, by its type or
   its name), not an object, archive or assembly */
static int callers_source(struct filespec *f)
{
    int ty = f->type & AFF_TYPE_MASK;
    const char *e = strrchr(f->name, '.');
    if (f->type & AFF_TYPE_LIB)
        return 0;
    if (ty == AFF_TYPE_C || ty == AFF_TYPE_PC)
        return 1;
    return ty == AFF_TYPE_NONE && e && (!strcmp(e, ".c") || !strcmp(e, ".pc") || !strcmp(e, ".ph"));
}
#endif

int main(int argc, char **argv)
{
    PECCState *s, *s1;
    int ret, opt, n = 0, t = 0, done;
    /* OPTI_IRCALLERS: the making of the file (0: one making; 1 the first,
       2 a later one, 3 the last, without the facts: they did not hold),
       the file it makes */
    int callers = 0, callers_n = 0, callers_round = 0;
    unsigned start_time = 0, end_time = 0;
    const char *first_file;
    int argc0 = argc;
    char **argv0 = argv;
    FILE *ppfp = NULL;

redo:
    argc = argc0, argv = argv0;
    s = s1 = pecc_new();
#ifdef CONFIG_PECC_LIBDIR_EXE
    set_lib_path_exe(s);
#endif
    opt = pecc_parse_args(s, &argc, &argv);

    if (n == 0) {
        ret = 0;
        if (opt == OPT_HELP) {
            fputs(help, stdout);
            if (s->verbose)
                goto help2;
        } else if (opt == OPT_HELP2) {
            help2: fputs(help2, stdout);
        } else if (s->verbose)
            printf("%s", version);

        if (opt == OPT_AR)
            ret = pecc_tool_ar(argc, argv);
        if (opt == OPT_PRINT_DIRS) {
            /* initialize search dirs */
            set_environment(s);
            s->nostdlib = 1; /* the paths, no crt objects */
            pecc_set_output_type(s, PECC_OUTPUT_EXE);
            print_search_dirs(s);
        }
        if (opt) {
            if (opt < 0) err:
                ret = 1;
            pecc_delete(s);
            return ret;
        }
        if (s->nb_files == 0) {
            pecc_error_noabort("no input files");
        } else if (s->to_c) {
            /* --to-c: one file; written by pecc_compile (libpecc.c) */
            if (s->nb_files != 1)
                pecc_error_noabort("--to-c takes one file");
            else if (s->output_type && s->output_type != PECC_OUTPUT_OBJ)
                pecc_error_noabort("--to-c writes C: no -E, -run or linking");
            s->output_type = PECC_OUTPUT_OBJ;
        } else if (s->output_type == PECC_OUTPUT_PREPROCESS) {
            if (s->outfile && 0!=strcmp("-",s->outfile)) {
                ppfp = pecc_fopen(s->outfile, "wb");
                if (!ppfp)
                    pecc_error_noabort("could not write '%s'", s->outfile);
            }
        } else if (s->output_type == PECC_OUTPUT_OBJ && !s->option_r) {
            if (s->nb_libraries)
                pecc_error_noabort("cannot specify libraries with -c");
            else if (s->nb_files > 1 && s->outfile)
                pecc_error_noabort("cannot specify output file with -c many files");
        }
        if (s->nb_errors)
            goto err;
        if (s->do_bench)
            start_time = getclock_ms();
    }

    set_environment(s);
    if (s->output_type == 0) /* (-M: a rule for each file, nothing linked) */
        s->output_type = s->just_deps ? PECC_OUTPUT_OBJ : PECC_OUTPUT_EXE;
    ret = pecc_set_output_type(s, s->output_type);
    if (ppfp)
        s->ppfp = ppfp;

    if (s->output_type == PECC_OUTPUT_PREPROCESS
        && (s->dflag & 16)) { /* -dt option */
        if (t)
            s->dflag |= 32;
        s->run_test = ++t;
        if (n)
            --n;
    }

#ifdef PECC_TARGET_X86_64
    /* OPTI_IRCALLERS: one file made more than once, into an object, or
       linked when it is the only one (static functions are known by
       name: two files' would be one); the first making quiet (its
       messages are the later one's: after an error another is made, with
       no facts, that says them all, the warnings before the error too) */
    if (!callers && (s->output_type == PECC_OUTPUT_OBJ || s->output_type == PECC_OUTPUT_EXE
                     || s->output_type == PECC_OUTPUT_DLL)
        && !s->to_c && !s->option_r && !s->just_deps && s->nb_files > n
        && pecc_opt(s, OPTI_IR) && pecc_opt(s, OPTI_IRRANGE) && (pecc_opt(s, OPTI_IRCALLERS) || pecc_opt(s, OPTI_IRRETURNS))
        && callers_source(s->files[n])) {
        int i, srcs = 0;
        for (i = 0; i < s->nb_files; i++)
            srcs += callers_source(s->files[i]);
        if (s->output_type == PECC_OUTPUT_OBJ || srcs == 1)
            callers = 1, callers_n = n, callers_round = 0;
    }
    if (callers == 1)
        s->warn_none = s->error_quiet = 1;
    ir_callers_begin(callers == 3 ? 0 : callers);
#endif

    /* compile or add each files or library */
    first_file = NULL;
    while (0 == ret) {
        struct filespec *f = s->files[n];
        s->filetype = f->type;
        if (f->type & AFF_TYPE_LIB) {
            ret = pecc_add_library(s, f->name);
        } else {
            if (1 == s->verbose)
                printf("-> %s\n", f->name);
            if (!first_file)
                first_file = f->name;
            if (s->to_c) /* whatever its name: Personal C */
                s->filetype = (f->type & ~AFF_TYPE_MASK) | AFF_TYPE_PC;
            ret = pecc_add_file(s, f->name);
        }
        if (++n == s->nb_files)
            break;
        if (s->output_type == PECC_OUTPUT_OBJ && !s->option_r)
            break;
    }

    if (s->do_bench)
        end_time = getclock_ms();

    if (s->run_test) {
        t = 0;
    } else if (s->output_type == PECC_OUTPUT_PREPROCESS) {
        ;
    } else if (0 == ret && s->to_c) {
        if (s->gen_deps)
            ret = gen_makedeps(s, s->outfile && strcmp(s->outfile, "-") ? s->outfile
                            : to_c_outputfile(first_file), s->deps_outfile);
    } else if (0 == ret) {
#ifdef PECC_TARGET_X86_64
        /* OPTI_IRCALLERS: another making when the first is done, or when
           a function's facts did not hold (dropped: at most 8 times, then
           once without any) */
        if (callers == 1 || callers == 2) {
            int more = ir_callers_end(s);
            if (more) {
                callers = callers == 1 || ++callers_round < 8 ? 2 : 3;
                pecc_delete(s);
                n = callers_n;
                goto redo;
            }
        }
        if (callers) {
            ir_callers_begin(0);
            callers = 0;
        }
#endif
        if (!s->outfile)
            s->outfile = default_outputfile(s, first_file);
        if (!s->just_deps)
            ret = pecc_output_file(s, s->outfile);
        if (!ret && s->gen_deps)
            ret = gen_makedeps(s, s->outfile, s->deps_outfile);
    }

#ifdef PECC_TARGET_X86_64
    if (callers) { /* (the making failed) */
        ir_callers_begin(0);
        if (callers == 1) {
            callers = 3;
            pecc_delete(s);
            n = callers_n;
            goto redo;
        }
        callers = 0;
    }
#endif
    done = 1;
    if (t)
        done = 0; /* more tests with -dt -E */
    else if (ret) {
        ret = 1;
    } else if (n < s->nb_files)
        done = 0; /* compile more files with -c */
    else if (s->do_bench)
        pecc_print_stats(s, end_time - start_time);

    pecc_delete(s);
    if (!done)
        goto redo;
    if (ppfp && close_written(ppfp)) {
        fprintf(stderr, "pecc: error: could not write the output of -E\n");
        ret = 1;
    }
    return ret;
}
