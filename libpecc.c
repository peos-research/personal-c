/* PECC: the compiler's state, its options and files */
#ifndef ONE_SOURCE
# define ONE_SOURCE 1
#endif

#if ONE_SOURCE
#include "peccpp.c"
#include "peccgen.c"
#include "peccdbg.c"
#include "peccopt.c"
#include "peccasm.c"
#include "peccelf.c"
#if defined(PECC_TARGET_ARM64)
#include "arm64-gen.c"
#include "arm64-link.c"
#include "arm64-asm.c"
#elif defined(PECC_TARGET_X86_64)
#include "x86_64-gen.c"
#include "x86_64-link.c"
#include "x86-asm.c"
#else
#error unknown target
#endif
#endif /* ONE_SOURCE */

#include "pecc.h"

/********************************************************/
/* global variables */

/* XXX: get rid of this ASAP (or maybe not) */
ST_DATA struct PECCState *pecc_state;
/* an array of pointers to memory to be free'd after errors */
ST_DATA void** stk_data;
ST_DATA int nb_stk_data;
/* option -d<num> (for general development purposes) */
ST_DATA int g_debug;

/********************************************************/
/********************************************************/

PUB_FUNC void pecc_enter_state(PECCState *s1)
{
    if (s1->error_set_jmp_enabled)
        return;
    pecc_state = s1;
}

PUB_FUNC void pecc_exit_state(PECCState *s1)
{
    if (s1->error_set_jmp_enabled)
        return;
    pecc_state = NULL;
}

/********************************************************/
/* copy a string and truncate it. */
ST_FUNC char *pstrcpy(char *buf, size_t buf_size, const char *s)
{
    char *q, *q_end;
    int c;

    if (buf_size > 0) {
        q = buf;
        q_end = buf + buf_size - 1;
        while (q < q_end) {
            c = *s++;
            if (c == '\0')
                break;
            *q++ = c;
        }
        *q = '\0';
    }
    return buf;
}

/* strcat and truncate. */
ST_FUNC char *pstrcat(char *buf, size_t buf_size, const char *s)
{
    size_t len;
    len = strlen(buf);
    if (len < buf_size)
        pstrcpy(buf + len, buf_size - len, s);
    return buf;
}

ST_FUNC char *pstrncpy(char *out, size_t buf_size, const char *s, size_t num)
{
    if (num >= buf_size)
        num = buf_size - 1;
    memcpy(out, s, num);
    out[num] = '\0';
    return out;
}

/* extract the basename of a file */
PUB_FUNC char *pecc_basename(const char *name)
{
    char *p = (char *)strchr(name, 0);
    while (p > name && !IS_DIRSEP(p[-1]))
        --p;
    return p;
}

/* extract extension part of a file
 *
 * (if no extension, return pointer to end-of-string)
 */
PUB_FUNC char *pecc_fileextension (const char *name)
{
    char *b = pecc_basename(name);
    char *e = strrchr(b, '.');
    return e ? e : strchr(b, 0);
}

ST_FUNC char *pecc_load_text(FILE *fp)
{
    int len = fseek(fp, 0, SEEK_END) ? -1 : (int)ftell(fp);
    char *buf = load_data(fp, 0, len + 1);
    buf[len] = 0;
    return buf;
}

/* replace *pp by copy of 'str' or NULL */
static void pecc_set_str(char **pp, const char *str)
{
    pecc_free(*pp);
    *pp = str ? pecc_strdup(str) : NULL;
}

/* set/append 'str' to *pp (separated by 'sep' unless 0) */
static void pecc_concat_str(char **pp, const char *str, int sep)
{
    int l = *pp ? strlen(*pp) + !!sep : 0;
    *pp = pecc_realloc(*pp, l + strlen(str) + 1);
    if (l && sep) ((*pp)[l - 1] = sep);
    strcpy(*pp + l, str);
}

/********************************************************/
/* memory management */

/* we'll need the actual versions for a minute */
#undef free
#undef realloc

static void *reallocator(void *ptr, unsigned long size)
{
    void *ptr1;
    if (size == 0) {
        free(ptr);
        ptr1 = NULL;
    } else {
        ptr1 = realloc(ptr, size);
        if (!ptr1) { /* cover: out of memory */
            fprintf(stderr, "pecc: memory full\n");
            exit (1);
        }
    }
    return ptr1;
}

#if CONFIG_PECC_POSIX
ST_FUNC void libc_free(void *ptr)
{
    free(ptr);
}
#endif

/* defined to be not used */
#define free(p) use_pecc_free(p)
#define realloc(p, s) use_pecc_realloc(p, s)

/* in case MEM_DEBUG is #defined */
#undef pecc_free
#undef pecc_malloc
#undef pecc_realloc
#undef pecc_mallocz
#undef pecc_strdup

PUB_FUNC void pecc_free(void *ptr)
{
    reallocator(ptr, 0);
}

PUB_FUNC void *pecc_malloc(unsigned long size)
{
    return reallocator(0, size);
}

PUB_FUNC void *pecc_realloc(void *ptr, unsigned long size)
{
    return reallocator(ptr, size);
}

PUB_FUNC void *pecc_mallocz(unsigned long size)
{
    void *ptr;
    ptr = pecc_malloc(size);
    if (size)
        memset(ptr, 0, size);
    return ptr;
}

PUB_FUNC char *pecc_strdup(const char *str)
{
    char *ptr;
    ptr = pecc_malloc(strlen(str) + 1);
    strcpy(ptr, str);
    return ptr;
}

#ifdef MEM_DEBUG

#define MEM_DEBUG_MAGIC1 0xFEEDDEB1
#define MEM_DEBUG_MAGIC2 0xFEEDDEB2
#define MEM_DEBUG_MAGIC3 0xFEEDDEB3
#define MEM_DEBUG_FILE_LEN 40
#define MEM_DEBUG_CHECK3(header) \
    (((unsigned char *) header->magic3) + header->size)
#define MEM_USER_PTR(header) \
    ((char *)header + offsetof(mem_debug_header_t, magic3))
#define MEM_HEADER_PTR(ptr) \
    (mem_debug_header_t *)((char*)ptr - offsetof(mem_debug_header_t, magic3))

struct mem_debug_header {
    unsigned magic1;
    unsigned size;
    struct mem_debug_header *prev;
    struct mem_debug_header *next;
    int line_num;
    char file_name[MEM_DEBUG_FILE_LEN];
    unsigned magic2;
    ALIGNED(16) unsigned char magic3[4];
};

typedef struct mem_debug_header mem_debug_header_t;

static mem_debug_header_t *mem_debug_chain;
static unsigned mem_cur_size;
static unsigned mem_max_size;
static int nb_states;

static mem_debug_header_t *malloc_check(void *ptr, const char *msg)
{
    mem_debug_header_t * header = MEM_HEADER_PTR(ptr);
    if (header->magic1 != MEM_DEBUG_MAGIC1 ||
        header->magic2 != MEM_DEBUG_MAGIC2 ||
        read32le(MEM_DEBUG_CHECK3(header)) != MEM_DEBUG_MAGIC3 ||
        header->size == (unsigned)-1) {
        fprintf(stderr, "%s check failed\n", msg);
        if (header->magic1 == MEM_DEBUG_MAGIC1)
            fprintf(stderr, "%s:%u: block allocated here.\n",
                header->file_name, header->line_num);
        exit(1);
    }
    return header;
}

PUB_FUNC void *pecc_malloc_debug(unsigned long size, const char *file, int line)
{
    int ofs;
    mem_debug_header_t *header;
    if (!size)
        return NULL;
    header = pecc_malloc(sizeof(mem_debug_header_t) + size);
    header->magic1 = MEM_DEBUG_MAGIC1;
    header->magic2 = MEM_DEBUG_MAGIC2;
    header->size = size;
    write32le(MEM_DEBUG_CHECK3(header), MEM_DEBUG_MAGIC3);
    header->line_num = line;
    ofs = strlen(file) + 1 - MEM_DEBUG_FILE_LEN;
    strcpy(header->file_name, file + (ofs > 0 ? ofs : 0));
    header->next = mem_debug_chain;
    header->prev = NULL;
    if (header->next)
        header->next->prev = header;
    mem_debug_chain = header;
    mem_cur_size += size;
    if (mem_cur_size > mem_max_size)
        mem_max_size = mem_cur_size;
    return MEM_USER_PTR(header);
}

PUB_FUNC void pecc_free_debug(void *ptr)
{
    mem_debug_header_t *header;
    if (!ptr)
        return;
    header = malloc_check(ptr, "pecc_free");
    mem_cur_size -= header->size;
    header->size = (unsigned)-1;
    if (header->next)
        header->next->prev = header->prev;
    if (header->prev)
        header->prev->next = header->next;
    if (header == mem_debug_chain)
        mem_debug_chain = header->next;
    pecc_free(header);
}

PUB_FUNC void *pecc_mallocz_debug(unsigned long size, const char *file, int line)
{
    void *ptr;
    ptr = pecc_malloc_debug(size,file,line);
    if (size)
        memset(ptr, 0, size);
    return ptr;
}

PUB_FUNC void *pecc_realloc_debug(void *ptr, unsigned long size, const char *file, int line)
{
    mem_debug_header_t *header;
    int mem_debug_chain_update = 0;

    if (!ptr)
        return pecc_malloc_debug(size, file, line);
    if (!size) {
        pecc_free_debug(ptr);
        return NULL;
    }
    header = malloc_check(ptr, "pecc_realloc");
    mem_cur_size -= header->size;
    mem_debug_chain_update = (header == mem_debug_chain);
    header = pecc_realloc(header, sizeof(mem_debug_header_t) + size);
    header->size = size;
    write32le(MEM_DEBUG_CHECK3(header), MEM_DEBUG_MAGIC3);
    if (header->next)
        header->next->prev = header;
    if (header->prev)
        header->prev->next = header;
    if (mem_debug_chain_update)
        mem_debug_chain = header;
    mem_cur_size += size;
    if (mem_cur_size > mem_max_size)
        mem_max_size = mem_cur_size;
    return MEM_USER_PTR(header);
}

PUB_FUNC char *pecc_strdup_debug(const char *str, const char *file, int line)
{
    char *ptr;
    ptr = pecc_malloc_debug(strlen(str) + 1, file, line);
    strcpy(ptr, str);
    return ptr;
}

PUB_FUNC void pecc_memcheck(int d)
{
    nb_states += d;
    if (0 == nb_states && mem_cur_size) {
        mem_debug_header_t *header = mem_debug_chain;
        fflush(stdout);
        fprintf(stderr, "MEM_DEBUG: mem_leak= %d bytes, mem_max_size= %d bytes\n",
            mem_cur_size, mem_max_size);
        while (header) {
            fprintf(stderr, "%s:%u: error: %u bytes leaked\n",
                header->file_name, header->line_num, header->size);
            header = header->next;
        }
        fflush(stderr);
        mem_cur_size = 0;
        mem_max_size = 0;
        mem_debug_chain = NULL;
#if MEM_DEBUG-0 == 2
        exit(2);
#endif
    }
}

/* restore the debug versions */
#define pecc_free(ptr)           pecc_free_debug(ptr)
#define pecc_malloc(size)        pecc_malloc_debug(size, __FILE__, __LINE__)
#define pecc_mallocz(size)       pecc_mallocz_debug(size, __FILE__, __LINE__)
#define pecc_realloc(ptr,size)   pecc_realloc_debug(ptr, size, __FILE__, __LINE__)
#define pecc_strdup(str)         pecc_strdup_debug(str, __FILE__, __LINE__)

#endif /* MEM_DEBUG */

/* for #pragma once */
ST_FUNC int normalized_PATHCMP(const char *f1, const char *f2)
{
#if CONFIG_PECC_POSIX
    char *p1, *p2;
    int ret = 1;
    if (!!(p1 = realpath(f1, NULL))) {
        if (!!(p2 = realpath(f2, NULL))) {
            ret = PATHCMP(p1, p2);
            libc_free(p2); /* realpath() requirement */
        }
        libc_free(p1);
    }
    return ret;
#else
    /* no links in pecc: the normalized paths of two files that exist */
    char p1[FILE_PATH_MAX], p2[FILE_PATH_MAX];
    struct file_info fi;
    if (file_path(f1, p1) || file_stat(p1, &fi) || file_path(f2, p2) || file_stat(p2, &fi))
        return 1;
    return PATHCMP(p1, p2);
#endif
}

ST_FUNC char *pecc_getcwd(char *buf, int size)
{
#if CONFIG_PECC_POSIX
    if (!getcwd(buf, size))
#else
    if (file_cwd(buf, size) < 0)
#endif
        buf[0] = 0;
    return buf;
}

/********************************************************/
/* dynarrays */

ST_FUNC void dynarray_add(void *ptab, int *nb_ptr, void *data)
{
    int nb, nb_alloc;
    void **pp;

    nb = *nb_ptr;
    pp = *(void ***)ptab;
    /* every power of two we double array size */
    if ((nb & (nb - 1)) == 0) {
        if (!nb)
            nb_alloc = 1;
        else
            nb_alloc = nb * 2;
        pp = pecc_realloc(pp, nb_alloc * sizeof(void *));
        *(void***)ptab = pp;
    }
    pp[nb++] = data;
    *nb_ptr = nb;
}

ST_FUNC void dynarray_reset(void *pp, int *n)
{
    void **p;
    for (p = *(void***)pp; *n; ++p, --*n)
        if (*p)
            pecc_free(*p);
    pecc_free(*(void**)pp);
    *(void**)pp = NULL;
}

static void dynarray_split(char ***argv, int *argc, const char *p, int sep)
{
    int qot, c;
    CString str;
    for (;;) {
        while (c = (unsigned char)*p, c <= ' ' && c != '\0')
            ++p;
        if (c == '\0')
            break;
        cstr_new(&str);
        qot = 0;
        do {
            ++p;
            if (sep) { /* e.g. to split -Wl,-opt,arg */
                if (c == sep)
                    break;
            } else {
                /* e.g. for pecc_set_options() or "pecc @listfile" */
                if (c == '\\' && (*p == '"' || *p == '\\')) {
                    c = *p++;
                } else if (c == '"') {
                    qot ^= 1;
                    continue;
                } else if (c <= ' ' && !qot) {
                    break;
                }
            }
            cstr_ccat(&str, c);
        } while (c = (unsigned char)*p, c != '\0');
        cstr_ccat(&str, '\0');
        //printf("<%s>\n", str.data);
        dynarray_add(argv, argc, str.data);
    }
}

static void pecc_split_path(PECCState *s, void *p_ary, int *p_nb_ary, const char *in)
{
    const char *p;
    do {
        int c;
        CString str;

        cstr_new(&str);
        for (p = in; c = *p, c != '\0' && c != PATHSEP[0]; ++p) {
            if (c == '{' && p[1] && p[2] == '}') {
                c = p[1], p += 2;
                if (c == 'B')
                    cstr_cat(&str, s->pecc_lib_path, -1);
                if (c == 'R')
                    cstr_cat(&str, CONFIG_SYSROOT, -1);
                if (c == 'f' && file) {
                    /* substitute current file's dir */
                    const char *f = file->true_filename;
                    const char *b = pecc_basename(f);
                    if (b > f)
                        cstr_cat(&str, f, b - f - 1);
                    else
                        cstr_cat(&str, ".", 1);
                }
            } else {
                cstr_ccat(&str, c);
            }
        }
        if (str.size) {
            cstr_ccat(&str, '\0');
            dynarray_add(p_ary, p_nb_ary, str.data);
        }
        in = p+1;
    } while (*p);
}

/********************************************************/
/* warning / error */

/* warn_... option bits */
#define WARN_ON  1 /* warning is on (-Woption) */
#define WARN_ERR 2 /* warning is an error (-Werror=option) */
#define WARN_NOE 4 /* warning is not an error (-Wno-error=option) */

/* error1() modes */
enum { ERROR_WARN, ERROR_NOABORT, ERROR_ERROR };

static void error1(int mode, const char *fmt, va_list ap)
{
    BufferedFile **pf, *f;
    PECCState *s1 = pecc_state;
    CString cs;
    int line = 0, flags = tok_flags;

    pecc_exit_state(s1);

    if (mode == ERROR_WARN) {
        if (s1->warn_error)
            mode = ERROR_ERROR;
        if (s1->warn_num) {
            /* handle pecc_warning_c(warn_option)(fmt, ...) */
            int wopt = *(&s1->warn_none + s1->warn_num);
            s1->warn_num = 0;
            if (0 == (wopt & WARN_ON))
                return;
            if (wopt & WARN_ERR)
                mode = ERROR_ERROR;
            if (wopt & WARN_NOE)
                mode = ERROR_WARN;
        }
        if (s1->warn_none)
            return;
    }
    /* pecc: OPTI_REGVARS' pass 1 over a function says nothing: an
       error ends it (peccgen.c's rv_body), and pass 2, generated as at -O0
       then, gives the messages that -O0 gives */
    if (s1 && s1->opt_quiet) {
        if (mode == ERROR_ERROR && s1->error_set_jmp_enabled) {
            /* what pass 1 pushed on stk_data (asm_instr's string) is freed
               now, while its frames are there, as below: left behind, a
               later error would free it from frames long gone */
            while (nb_stk_data > s1->opt_quiet_stk)
                pecc_free(*(void**)stk_data[--nb_stk_data]);
            longjmp(s1->error_jmp_buf, 1); /* (the compilation goes on) */
        }
        return;
    }
    /* (not one that ends the program here) */
    if (s1 && s1->error_quiet && mode != ERROR_WARN
        && (mode == ERROR_NOABORT || s1->error_set_jmp_enabled))
        goto counted;

    cstr_new(&cs);
    if (fmt[0] == '%' && fmt[1] == 'i' && fmt[2] == ':')
        line = va_arg(ap, int), fmt += 3;
    f = NULL;
    if (s1->error_set_jmp_enabled) { /* we're called while parsing a file */
        /* use upper file if inline ":asm:" or token ":paste:" */
        for (f = file; f && f->filename[0] == ':'; f = f->prev)
            flags = f->prev_tok_flags;
    }
    if (f) {
        for (pf = s1->include_stack; pf < s1->include_stack_ptr; pf++)
            cstr_printf(&cs, "In file included from %s:%d:\n",
                (*pf)->filename, (*pf)->line_num - 1);
        if (0 == line)
            line = f->line_num - ((flags & TOK_FLAG_BOL) && !macro_ptr);
        cstr_printf(&cs, "%s:%d: ", f->filename, line);
    } else if (s1->current_filename) {
        cstr_printf(&cs, "%s: ", s1->current_filename);
    } else {
        cstr_printf(&cs, "pecc: ");
    }
    cstr_printf(&cs, mode == ERROR_WARN ? "warning: " : "error: ");
    if (pp_expr > 1)
        pp_error(&cs); /* special handler for preprocessor expression errors */
    else
        cstr_vprintf(&cs, fmt, ap);
    if (s1 && s1->output_type == PECC_OUTPUT_PREPROCESS && s1->ppfp == stdout && !s1->ppstr)
        printf("\n"); /* print a newline during pecc -E */
    fflush(stdout); /* flush -v output */
    fprintf(stderr, "%s\n", (char*)cs.data);
    fflush(stderr); /* print error/warning now */
    cstr_free(&cs);
counted:
    if (mode != ERROR_WARN)
        s1->nb_errors++;
    if (mode == ERROR_ERROR && s1->error_set_jmp_enabled) {
        while (nb_stk_data)
            pecc_free(*(void**)stk_data[--nb_stk_data]);
        longjmp(s1->error_jmp_buf, 1);
    }
}

/* error without aborting current compilation */
PUB_FUNC int _pecc_error_noabort(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_NOABORT, fmt, ap);
    va_end(ap);
    return -1;
}

#undef _pecc_error
PUB_FUNC void _pecc_error(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_ERROR, fmt, ap);
    exit(1);
}
#define _pecc_error use_pecc_error_noabort

PUB_FUNC void _pecc_warning(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    error1(ERROR_WARN, fmt, ap);
    va_end(ap);
}

/********************************************************/
/* I/O layer */

ST_FUNC void pecc_open_bf(PECCState *s1, const char *filename, int initlen)
{
    BufferedFile *bf;
    int buflen = initlen ? initlen : IO_BUF_SIZE;

    bf = pecc_mallocz(sizeof(BufferedFile) + buflen);
    bf->buf_ptr = bf->buffer;
    bf->buf_end = bf->buffer + initlen;
    bf->buf_end[0] = CH_EOB; /* put eob symbol */
    pstrcpy(bf->filename, sizeof(bf->filename), filename);
    bf->true_filename = bf->filename;
    bf->line_num = 1;
    bf->ifdef_depth = s1->ifdef_stack ? s1->ifdef_stack_ptr - s1->ifdef_stack : 0;
    bf->fp = NULL;
    bf->prev = file;
    bf->prev_tok_flags = tok_flags;
    file = bf;
    tok_flags = TOK_FLAG_BOL | TOK_FLAG_BOF;
}

ST_FUNC void pecc_close(void)
{
    PECCState *s1 = pecc_state;
    BufferedFile *bf = file;
    if (bf->fp && bf->fp != stdin)
        fclose(bf->fp);
    if (bf->whole || (bf->fp && bf->fp != stdin))
        total_lines += bf->line_num - 1;
    if (bf->true_filename != bf->filename)
        pecc_free(bf->true_filename);
    file = bf->prev;
    tok_flags = bf->prev_tok_flags;
    pecc_free(bf);
}

static FILE *_pecc_open(PECCState *s1, const char *filename)
{
    FILE *fp;
    if (strcmp(filename, "-") == 0)
        fp = stdin, filename = "<stdin>";
    else
        fp = fopen(filename, "rb");
    if ((s1->verbose == 2 && fp) || s1->verbose == 3)
        printf("%s %*s%s\n", !fp ? "nf":"->",
               (int)(s1->include_stack_ptr - s1->include_stack), "", filename);
    return fp;
}

/* an included file: read whole and closed, as includes nest up to
   INCLUDE_STACK_SIZE deep and the OS's libc has 64 files open at most */
ST_FUNC int pecc_open(PECCState *s1, const char *filename)
{
    /* (#include "-": a file of that name, not standard input) */
    FILE *fp = _pecc_open(s1, strcmp(filename, "-") ? filename : "./-");
    char *text = NULL;
    int size = 0, n;

    if (!fp)
        return -1;
    do {
        text = pecc_realloc(text, size + IO_BUF_SIZE);
        n = fread(text + size, 1, IO_BUF_SIZE, fp);
        size += n;
    } while (n == IO_BUF_SIZE);
    fclose(fp);
    pecc_open_bf(s1, filename, size);
    memcpy(file->buffer, text, size);
    pecc_free(text);
    file->whole = 1;
    total_bytes += size;
    return 0;
}

/* Personal C (.pc, .ph; --to-c): the file preprocessed into memory, as
   pecc -E writes it but for -P and -d (the front reads the line markers),
   then checked and lowered to C by the front (peccpc.c); a .ph, and a .i
   given to --to-c, as written. No second program, no temporary file. The
   C in *c (malloc'd) and *len; -1 after errors (the front's are printed
   and counted) */
static int pecc_lower_pc(PECCState *s1, const char *name, FILE *fp, char **c, size_t *len)
{
    const char *ext = pecc_fileextension(name);
    int header = !strcmp(ext, ".ph");
    int as_written = header || (s1->to_c && !strcmp(ext, ".i"));
    CString text;
    int n;

    if (!pecc_pc_front || (header && !s1->to_c)) {
        if (fp != stdin)
            fclose(fp);
        if (header && pecc_pc_front)
            return pecc_error_noabort("%s is a Personal C header: pecc --to-c %s writes it as C", name, name);
        return pecc_error_noabort("%s: Personal C is not in this build of pecc", name);
    }
    cstr_new(&text);
    if (as_written) {
        char buf[4096];
        size_t r;
        while ((r = fread(buf, 1, sizeof buf, fp)) > 0)
            cstr_cat(&text, buf, (int)r);
        if (fp != stdin)
            fclose(fp);
    } else {
        int output_type = s1->output_type, do_bench = s1->do_bench;
        unsigned char Pflag = s1->Pflag, dflag = s1->dflag;

        pecc_enter_state(s1);
        s1->stack_from = __builtin_frame_address(0);
        s1->error_set_jmp_enabled = 1;
        s1->output_type = PECC_OUTPUT_PREPROCESS; /* -E's: pragmas kept */
        s1->Pflag = LINE_MACRO_OUTPUT_FORMAT_GCC;
        s1->dflag = 0;
        s1->do_bench = 0;
        s1->ppstr = &text;
        if (setjmp(s1->error_jmp_buf) == 0) {
            pecc_open_bf(s1, name, 0);
            file->fp = fp;
            preprocess_start(s1, AFF_TYPE_C);
            peccgen_init(s1);
            pecc_preprocess(s1);
        }
        peccgen_finish(s1);
        preprocess_end(s1);
        s1->ppstr = NULL;
        s1->output_type = output_type;
        s1->Pflag = Pflag;
        s1->dflag = dflag;
        s1->do_bench = do_bench;
        s1->error_set_jmp_enabled = 0;
        pecc_exit_state(s1);
        if (s1->nb_errors) {
            cstr_free(&text);
            return -1;
        }
    }
    cstr_ccat(&text, 0);
    n = pecc_pc_front(text.data, strcmp(name, "-") ? name : "<stdin>", header, c, len);
    cstr_free(&text);
    if (n) {
        s1->nb_errors += n;
        return -1;
    }
    return 0;
}

/* --to-c: the C to -o's file, or to standard output */
static int pecc_write_c(PECCState *s1, const char *c, size_t len)
{
    const char *out = s1->outfile && strcmp(s1->outfile, "-") ? s1->outfile : NULL;
    FILE *f = out ? fopen(out, "wb") : stdout;
    if (!f)
        return pecc_error_noabort("could not write '%s'", out);
    if (fwrite(c, 1, len, f) != len || (out ? fclose(f) : fflush(f))) {
        if (out)
            remove(out);
        return pecc_error_noabort("could not write '%s'", out ? out : "<stdout>");
    }
    return 0;
}

/* compile the file opened in 'file'. Return non zero if errors. */
static int pecc_compile(PECCState *s1, int filetype, const char *str, FILE *fp)
{
    char *lowered = NULL;
    size_t lowered_len = 0;

    /* a .pc (not -E): compiled as the C it lowers to, from memory; its
       #line markers name the .pc's lines in messages and DWARF */
    if ((filetype & AFF_TYPE_PC) && s1->output_type != PECC_OUTPUT_PREPROCESS) {
        int ret = pecc_lower_pc(s1, str, fp, &lowered, &lowered_len);
        if (ret == 0 && s1->to_c)
            ret = pecc_write_c(s1, lowered, lowered_len);
        if (ret || s1->to_c) {
            (free)(lowered); /* the front's malloc */
            return ret;
        }
        filetype = AFF_TYPE_C | AFF_PC_LOWERED;
        fp = NULL;
    }

    /* Here we enter the code section where we use the global variables for
       parsing and code generation (peccpp.c, peccgen.c, <target>-gen.c).
       Other threads need to wait until we're done.

       Alternatively we could use thread local storage for those global
       variables, which may or may not have advantages */

    pecc_enter_state(s1);
    s1->stack_from = __builtin_frame_address(0);
    s1->error_set_jmp_enabled = 1;

    if (setjmp(s1->error_jmp_buf) == 0) {

        if (lowered) {
            pecc_open_bf(s1, str, (int)lowered_len);
            memcpy(file->buffer, lowered, lowered_len);
        } else {
            pecc_open_bf(s1, str, 0);
            file->fp = fp;
        }

        preprocess_start(s1, filetype);
        peccgen_init(s1);

        if (s1->output_type == PECC_OUTPUT_PREPROCESS) {
            pecc_preprocess(s1);
        } else {
            peccelf_begin_file(s1);
            pecc_opt_begin_file(s1);
            if (filetype & (AFF_TYPE_ASM | AFF_TYPE_ASMPP)) {
                pecc_assemble(s1, !!(filetype & AFF_TYPE_ASMPP));
            } else {
                peccgen_compile(s1);
            }
            peccelf_end_file(s1);
        }
    }
    peccgen_finish(s1);
    preprocess_end(s1);
    s1->error_set_jmp_enabled = 0;
    pecc_exit_state(s1);
    (free)(lowered);
    return s1->nb_errors != 0 ? -1 : 0;
}

/* define a preprocessor symbol. value can be NULL, sym can be "sym=val" */
LIBPECCAPI void pecc_define_symbol(PECCState *s1, const char *sym, const char *value)
{
    const char *eq;
    if (NULL == (eq = strchr(sym, '=')))
        eq = strchr(sym, 0);
    if (NULL == value)
        value = *eq ? eq + 1 : "1";
    cstr_printf(&s1->cmdline_defs, "#define %.*s %s\n", (int)(eq-sym), sym, value);
}

/* undefine a preprocessor symbol */
LIBPECCAPI void pecc_undefine_symbol(PECCState *s1, const char *sym)
{
    cstr_printf(&s1->cmdline_defs, "#undef %s\n", sym);
}

LIBPECCAPI PECCState *pecc_new(void)
{
    PECCState *s;

    s = pecc_mallocz(sizeof(PECCState));
#ifdef MEM_DEBUG
    pecc_memcheck(1);
#endif

#undef gnu_ext
    s->gnu_ext = 1;
    s->pecc_ext = 1;
    s->nocommon = 1;
    s->dollars_in_identifiers = 1; /*on by default like in gcc/clang*/
    s->cversion = 199901; /* default unless -std=c11 is supplied */
    s->warn_implicit_function_declaration = 1;
    s->warn_discarded_qualifiers = 1;
    s->ms_extensions = 1;
    s->unwind_tables = 1;
    s->opt_limit = -1; /* -fopt-limit=N: none */
#ifdef PECC_TARGET_X86_64
#if CONFIG_PECC_CPU_LEVEL
    s->isa = s->isa_arch = vec_isa_level(vec_isa_native()); /* -march= replaces it */
#else
    s->isa = s->isa_arch = PECC_DEFAULT_ISA; /* pecc: -march= replaces it */
#endif
#endif

#ifdef CHAR_IS_UNSIGNED
    s->char_is_unsigned = 1;
#endif
#ifdef CONFIG_NEW_DTAGS
    s->enable_new_dtags = 1;
#endif
    s->ppfp = stdout;
    /* might be used in error() before preprocess_start() */
    s->include_stack_ptr = s->include_stack;

    pecc_set_lib_path(s, CONFIG_PECCDIR);
#ifdef CONFIG_PECC_SWITCHES /* predefined options */
    pecc_set_options(s, CONFIG_PECC_SWITCHES);
#endif
    return s;
}

LIBPECCAPI void pecc_delete(PECCState *s1)
{
    /* free sections */
    peccelf_delete(s1);

    /* free library paths */
    dynarray_reset(&s1->library_paths, &s1->nb_library_paths);
    dynarray_reset(&s1->crt_paths, &s1->nb_crt_paths);

    /* free include paths */
    dynarray_reset(&s1->quote_include_paths, &s1->nb_quote_include_paths);
    dynarray_reset(&s1->include_paths, &s1->nb_include_paths);
    dynarray_reset(&s1->sysinclude_paths, &s1->nb_sysinclude_paths);
    dynarray_reset(&s1->after_include_paths, &s1->nb_after_include_paths);

    pecc_free(s1->pecc_lib_path);
    pecc_free(s1->soname);
    pecc_free(s1->rpath);
    pecc_free(s1->elfint);
    pecc_free(s1->elf_entryname);
    pecc_free(s1->init_symbol);
    pecc_free(s1->fini_symbol);
    pecc_free(s1->mapfile);
    pecc_free(s1->outfile);
    pecc_free(s1->deps_outfile);
    pecc_free(s1->deps_target);
    pecc_profile_free(s1);
    pecc_free(s1->opt_profile);
    pecc_free(s1->opt_profile_lib);
    dynarray_reset(&s1->files, &s1->nb_files);
    dynarray_reset(&s1->target_deps, &s1->nb_target_deps);
    dynarray_reset(&s1->pragma_libs, &s1->nb_pragma_libs);
    while (s1->nb_fp_pragmas) /* pecc: #pragma STDC FP_CONTRACT */
        pecc_free((char *)s1->fp_pragmas[--s1->nb_fp_pragmas].file);
    pecc_free(s1->fp_pragmas);
    while (s1->nb_simd_pragmas)
        pecc_free((char *)s1->simd_pragmas[--s1->nb_simd_pragmas].file);
    pecc_free(s1->simd_pragmas);
    dynarray_reset(&s1->argv, &s1->argc);
    dynarray_reset(&s1->link_argv, &s1->link_argc);
    cstr_free(&s1->cmdline_defs);
    cstr_free(&s1->cmdline_incl);
    pecc_free(s1->dState);
    /* free loaded dlls array */
    dynarray_reset(&s1->loaded_dlls, &s1->nb_loaded_dlls);
    pecc_free(s1);
#ifdef MEM_DEBUG
    pecc_memcheck(-1);
#endif
}

LIBPECCAPI int pecc_set_output_type(PECCState *s, int output_type)
{
    int i;
#ifdef CONFIG_PECC_PIE
    if (output_type == PECC_OUTPUT_EXE)
        output_type |= PECC_OUTPUT_DYN;
#endif
    s->output_type = output_type;

    if (!s->nostdinc) {
        /* default include paths */
        /* -isystem paths have already been handled */
        pecc_add_sysinclude_path(s, CONFIG_PECC_SYSINCLUDEPATHS);
    }
    /* pecc: -idirafter, as gcc's: searched after the system
       directories, with -nostdinc too */
    for (i = 0; i < s->nb_after_include_paths; i++)
        pecc_add_sysinclude_path(s, s->after_include_paths[i]);
    dynarray_reset(&s->after_include_paths, &s->nb_after_include_paths);

    if (output_type == PECC_OUTPUT_PREPROCESS) {
        s->do_debug = 0;
        return 0;
    }

    /* add sections */
    peccelf_new(s);

    if (output_type == PECC_OUTPUT_OBJ) {
        /* always elf for objects */
        s->output_format = PECC_OUTPUT_FORMAT_ELF;
        return 0;
    }

    if (!s->nostdlib_paths)
        pecc_add_library_path(s, CONFIG_PECC_LIBPATHS);

    /* paths for crt objects */
    pecc_split_path(s, &s->crt_paths, &s->nb_crt_paths, CONFIG_PECC_CRTPREFIX);
    if (!s->nostdlib)
        peccelf_add_crtbegin(s); /* may produce errors */
    return s->nb_errors ? -1 : 0;
}

LIBPECCAPI int pecc_add_include_path(PECCState *s, const char *pathname)
{
    pecc_split_path(s, &s->include_paths, &s->nb_include_paths, pathname);
    return 0;
}

LIBPECCAPI int pecc_add_sysinclude_path(PECCState *s, const char *pathname)
{
    pecc_split_path(s, &s->sysinclude_paths, &s->nb_sysinclude_paths, pathname);
    return 0;
}

LIBPECCAPI int pecc_add_library_path(PECCState *s, const char *pathname)
{
    pecc_split_path(s, &s->library_paths, &s->nb_library_paths, pathname);
    return 0;
}

LIBPECCAPI void pecc_set_lib_path(PECCState *s, const char *path)
{
    pecc_set_str(&s->pecc_lib_path, path);
}

/* add/update a 'DLLReference', Just find if level == -1  */
ST_FUNC DLLReference *pecc_add_dllref(PECCState *s1, const char *dllname, int level)
{
    DLLReference *ref = NULL;
    int i;
    for (i = 0; i < s1->nb_loaded_dlls; i++)
        if (0 == strcmp(s1->loaded_dlls[i]->name, dllname)) {
            ref = s1->loaded_dlls[i];
            break;
        }
    if (level == -1)
        return ref;
    if (ref) {
        if (level < ref->level)
            ref->level = level;
        ref->found = 1;
        return ref;
    }
    ref = pecc_mallocz(sizeof(DLLReference) + strlen(dllname));
    strcpy(ref->name, dllname);
    dynarray_add(&s1->loaded_dlls, &s1->nb_loaded_dlls, ref);
    ref->level = level;
    ref->index = s1->nb_loaded_dlls;
    return ref;
}

static int pecc_add_binary(PECCState *s1, int flags, const char *filename, FILE *fp)
{
    ElfW(Ehdr) ehdr;
    int obj_type;
    const char *saved_filename = s1->current_filename;
    int ret = 0;

    s1->current_filename = filename;
    obj_type = pecc_object_type(fp, &ehdr);
    fseek(fp, 0, SEEK_SET);

    switch (obj_type) {

    case AFF_BINTYPE_REL:
        ret = pecc_load_object_file(s1, fp, 0);
        break;

    case AFF_BINTYPE_AR:
        ret = pecc_load_archive(s1, fp, !(flags & AFF_WHOLE_ARCHIVE));
        break;

#if defined PECC_TARGET_UNIX
    case AFF_BINTYPE_DYN:
        ret = pecc_load_dll(s1, fp, filename, (flags & AFF_REFERENCED_DLL) != 0);
        break;

    default:
        /* as GNU ld, consider it is an ld script if not recognized */
        ret = pecc_load_ldscript(s1, fp);
        break;

#endif

    }

    fclose(fp);
    s1->current_filename = saved_filename;
    if (ret == FILE_NOT_RECOGNIZED)
        return pecc_error_noabort("%s: unrecognized file type", filename);
    return ret;
}

static int guess_filetype(const char *filename)
{
    int filetype = 0;
    if (1) {
        /* use a file extension to detect a filetype */
        const char *ext = pecc_fileextension(filename);
        if (ext[0]) {
            ext++;
            if (!strcmp(ext, "S"))
                filetype = AFF_TYPE_ASMPP;
            else if (!strcmp(ext, "s"))
                filetype = AFF_TYPE_ASM;
            else if (!PATHCMP(ext, "c")
                     || !PATHCMP(ext, "h")
                     || !PATHCMP(ext, "i"))
                filetype = AFF_TYPE_C;
            else if (!PATHCMP(ext, "pc") || !PATHCMP(ext, "ph"))
                filetype = AFF_TYPE_PC;
            else
                filetype |= AFF_TYPE_BIN;
        } else {
            filetype = AFF_TYPE_C;
        }
    }
    return filetype;
}

ST_FUNC int pecc_add_file_internal(PECCState *s1, const char *filename, int flags)
{
    FILE *fp;

    if (0 == (flags & AFF_TYPE_MASK))
        flags |= guess_filetype(filename);

    /* ignore binary files with -E */
    if (s1->output_type == PECC_OUTPUT_PREPROCESS
        && (flags & AFF_TYPE_BIN))
        return 0;

    /* open the file */
    fp = _pecc_open(s1, filename);
    if (!fp) {
        if (flags & AFF_PRINT_ERROR)
            pecc_error_noabort("file '%s' not found", filename);
        return FILE_NOT_FOUND;
    }

    if (flags & AFF_TYPE_BIN)
        return pecc_add_binary(s1, flags, filename, fp);

    dynarray_add(&s1->target_deps, &s1->nb_target_deps, pecc_strdup(filename));
    return pecc_compile(s1, flags, filename, fp);
}

LIBPECCAPI int pecc_add_file(PECCState *s, const char *filename)
{
    return pecc_add_file_internal(s, filename, s->filetype | AFF_PRINT_ERROR);
}

static int pecc_add_library_internal(PECCState *s1, const char *fmt,
    const char *filename, int flags, char **paths, int nb_paths)
{
    char buf[1024];
    int i, ret;

    for (i = 0; i < nb_paths; i++) {
        snprintf(buf, sizeof(buf), fmt, paths[i], filename);
        ret = pecc_add_file_internal(s1, buf, flags & ~AFF_PRINT_ERROR);
        if (ret != FILE_NOT_FOUND)
            return ret;
    }
    if (flags & AFF_PRINT_ERROR)
        pecc_error_noabort("%s '%s' not found",
            flags & AFF_TYPE_LIB ? "library" : "file", filename);
    return FILE_NOT_FOUND;
}

/* find and load a dll. Return non zero if not found */
ST_FUNC int pecc_add_dll(PECCState *s, const char *filename, int flags)
{
    return pecc_add_library_internal(s, "%s/%s", filename, flags,
        s->library_paths, s->nb_library_paths);
}

/* find [cross-]libpecc1.a and pecc helper objects in library path */
ST_FUNC int pecc_add_support(PECCState *s1, const char *filename)
{
    char buf[100];
    if (CONFIG_PECC_CROSSPREFIX[0])
        filename = strcat(strcpy(buf, CONFIG_PECC_CROSSPREFIX), filename);
    return pecc_add_dll(s1, filename, AFF_PRINT_ERROR);
}

#ifdef PECC_TARGET_UNIX
ST_FUNC int pecc_add_crt(PECCState *s1, const char *filename)
{
    return pecc_add_library_internal(s1, "%s/%s",
        filename, AFF_PRINT_ERROR, s1->crt_paths, s1->nb_crt_paths);
}
#endif

/* the library name is the same as the argument of the '-l' option */
LIBPECCAPI int pecc_add_library(PECCState *s, const char *libraryname)
{
    static const char * const libs[] = {
        "%s/lib%s.so",
        "%s/lib%s.a",
        NULL
    };
    int flags = AFF_TYPE_LIB | (s->filetype & AFF_WHOLE_ARCHIVE);
    /* if libraryname begins with a colon, it means search lib paths for
       exactly the following file, without lib prefix or anything */
    if (*libraryname == ':') {
        libraryname++;
    } else {
        const char * const *pp = libs;
        if (s->static_link)
            pp += sizeof(libs) / sizeof(*libs) - 2; /* only "%s/lib%s.a" */
        while (*pp) {
            int ret = pecc_add_library_internal(s, *pp,
                libraryname, flags, s->library_paths, s->nb_library_paths);
            if (ret != FILE_NOT_FOUND)
                return ret;
            ++pp;
        }
    }
    /* fallback to try file without pre- or sufffix */
    return pecc_add_dll(s, libraryname, flags | AFF_PRINT_ERROR);
}

/* handle #pragma comment(lib,) */
ST_FUNC void pecc_add_pragma_libs(PECCState *s1)
{
    int i;
    for (i = 0; i < s1->nb_pragma_libs; i++)
        pecc_add_library(s1, s1->pragma_libs[i]);
}

/********************************************************/
/* options parser */

static int strstart(const char *val, const char **str)
{
    const char *p, *q;
    p = *str;
    q = val;
    while (*q) {
        if (*p != *q)
            return 0;
        p++;
        q++;
    }
    *str = p;
    return 1;
}

struct lopt {
    PECCState *s;
    const char *opt, *arg;
    int match;
};

/* match linker option */
static int link_option(struct lopt *o, const char *q)
{
    const char *p;
    int c, r;
redo:
    /* there should be 1 or 2 dashes */
    p = o->opt;
    if (*p++ != '-')
        return 0;
    if (*p == '-')
        p++;
    r = 1;
    if (q[0] == '?') { /* check for no-/disable- prefix */
        ++q;
        if (p[0] == 'n' && p[1] == 'o' && p[2] == '-')
            p += 3, r = -1;
    }
    while ((c = *q) == *p) {
        if (c == '\0')
            goto succ; /* -Wl,-opt */
        ++p;
        if (c == '=')
            goto succ; /* -Wl,-opt=arg */
        ++q;
    }
    if (*p == '\0') {
        if (c == '|')
            goto succ;
        if (c == '=' || c == ':') {
            if (o->s->link_optind + 1 < o->s->link_argc) {
                p = o->s->link_argv[++o->s->link_optind];
                goto succ; /* -Wl,-opt,arg */
            }
            o->match = 1; /* -Wl,-opt -Wl,arg */
            return 0;
        }
    } else if (c == ':')
        goto succ; /* -Wl,-Iarg */
    while (*q)
        if (*q++ == '|')
            goto redo;
    return 0;
succ:
    o->arg = p;
    //printf("set %s '%s'\n", o->opt, o->arg);
    return r;
}

static void args_parser_add_file(PECCState *s, const char* filename, int filetype);

#define SET_OR_CLEAR(v,f) (v = r > 0 ? v | f : v & ~f)
#define SET_OR_CLEAR_2(v,f1,f2) (v = r > 0 ? v | f1 : v & ~f2)

/* set linker options */
static int pecc_set_linker(PECCState *s, const char *optarg)
{
    PECCState *s1 = s;

    dynarray_split(&s1->link_argv, &s1->link_argc, optarg, ',');

    while (s->link_optind < s->link_argc) {
        char *end = NULL;
        int ignoring = 0;
        struct lopt o = {0};
        int r;
        o.s = s;
        o.opt = s->link_argv[s->link_optind];

        if (link_option(&o, "Bsymbolic")) {
            s->symbolic = 1;
        } else if (link_option(&o, "nostdlib")) {
            s->nostdlib_paths = 1;
        } else if (link_option(&o, "e=|entry=")) {
            pecc_set_str(&s->elf_entryname, o.arg);
        } else if (link_option(&o, "image-base=|Ttext=")) {
            s->text_addr = strtoull(o.arg, &end, 16);
            s->has_text_addr = 1;
        } else if (link_option(&o, "init=")) {
            pecc_set_str(&s->init_symbol, o.arg);
            ignoring = 1;
        } else if (link_option(&o, "fini=")) {
            pecc_set_str(&s->fini_symbol, o.arg);
            ignoring = 1;
        } else if (link_option(&o, "Map=")) {
            pecc_set_str(&s->mapfile, o.arg);
            ignoring = 1;
        } else if (link_option(&o, "oformat=")) {
#if PTR_SIZE == 8
            if (0 == strncmp("elf64-", o.arg, 6))
#else
            if (0 == strncmp("elf32-", o.arg, 6))
#endif
                s->output_format = PECC_OUTPUT_FORMAT_ELF;
            else if (0==strcmp("binary", o.arg))
                s->output_format = PECC_OUTPUT_FORMAT_BINARY;
            else
                goto err;
        } else if (link_option(&o, "export-all-symbols|export-dynamic|E")) {
            s->rdynamic = 1;
        } else if (link_option(&o, "rpath=")) {
            pecc_concat_str(&s->rpath, o.arg, ':');
        } else if (link_option(&o, "dynamic-linker=|I:")) {
            pecc_set_str(&s->elfint, o.arg);
        } else if (link_option(&o, "enable-new-dtags")) {
            s->enable_new_dtags = 1;
        } else if (link_option(&o, "section-alignment=")) {
            s->section_align = strtoul(o.arg, &end, 16);
        } else if (link_option(&o, "soname=")) {
            pecc_set_str(&s->soname, o.arg);
        } else if (!!(r = link_option(&o, "?whole-archive"))) {
            SET_OR_CLEAR(s->filetype, AFF_WHOLE_ARCHIVE);
        } else if (link_option(&o, "znodelete")) {
            s->znodelete = 1;
        } else if (link_option(&o, "as-needed")) {
            ignoring = 1;
        } else if (link_option(&o, "O|O:")) {
            ignoring = 1;
        } else if (link_option(&o, "z=")) {
            ignoring = 1;
        } else if (link_option(&o, "L:")) {
            pecc_add_library_path(s, o.arg);
        } else if (link_option(&o, "l:")) {
            args_parser_add_file(s, o.arg, AFF_TYPE_LIB | (s->filetype & ~AFF_TYPE_MASK));
        } else if (o.match) {
            return 0; /* expecting argument with next '-Wl,' */
        } else {
    err:
            return pecc_error_noabort("unsupported linker option '%s'", o.opt);
        }
        if (ignoring)
            pecc_warning_c(warn_unsupported)("unsupported linker option '%s'", o.opt);
        ++s->link_optind;
    }
    return 0;
}

typedef struct PECCOption {
    const char *name;
    uint16_t index;
    uint16_t flags;
} PECCOption;

enum {
    PECC_OPTION_ignored = 0,
    PECC_OPTION_HELP,
    PECC_OPTION_HELP2,
    PECC_OPTION_v,
    PECC_OPTION_I,
    PECC_OPTION_D,
    PECC_OPTION_U,
    PECC_OPTION_P,
    PECC_OPTION_L,
    PECC_OPTION_B,
    PECC_OPTION_l,
    PECC_OPTION_bench,
    PECC_OPTION_g,
    PECC_OPTION_c,
    PECC_OPTION_dumpmachine,
    PECC_OPTION_dumpversion,
    PECC_OPTION_d,
    PECC_OPTION_static,
    PECC_OPTION_std,
    PECC_OPTION_shared,
    PECC_OPTION_soname,
    PECC_OPTION_o,
    PECC_OPTION_r,
    PECC_OPTION_Wl,
    PECC_OPTION_Wp,
    PECC_OPTION_W,
    PECC_OPTION_O,
    PECC_OPTION_m,
    PECC_OPTION_f,
    PECC_OPTION_isystem,
    PECC_OPTION_idirafter,
    PECC_OPTION_iquote,
    PECC_OPTION_iwithprefix,
    PECC_OPTION_include,
    PECC_OPTION_nostdinc,
    PECC_OPTION_nostdlib,
    PECC_OPTION_print_search_dirs,
    PECC_OPTION_rdynamic,
    PECC_OPTION_pthread,
    PECC_OPTION_w,
    PECC_OPTION_E,
    PECC_OPTION_M,
    PECC_OPTION_MD,
    PECC_OPTION_MF,
    PECC_OPTION_MM,
    PECC_OPTION_MMD,
    PECC_OPTION_MP,
    PECC_OPTION_MT,
    PECC_OPTION_x,
    PECC_OPTION_to_c,
    PECC_OPTION_ar,
};

#define PECC_OPTION_HAS_ARG 0x0001
#define PECC_OPTION_NOSEP   0x0002 /* cannot have space before option and arg */

static const PECCOption pecc_options[] = {
    { "h", PECC_OPTION_HELP, 0 },
    { "-help", PECC_OPTION_HELP, 0 },
    { "?", PECC_OPTION_HELP, 0 },
    { "hh", PECC_OPTION_HELP2, 0 },
    { "v", PECC_OPTION_v, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "-version", PECC_OPTION_v, 0 }, /* handle as verbose, also prints version*/
    { "I", PECC_OPTION_I, PECC_OPTION_HAS_ARG },
    { "D", PECC_OPTION_D, PECC_OPTION_HAS_ARG },
    { "U", PECC_OPTION_U, PECC_OPTION_HAS_ARG },
    { "P", PECC_OPTION_P, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "L", PECC_OPTION_L, PECC_OPTION_HAS_ARG },
    { "B", PECC_OPTION_B, PECC_OPTION_HAS_ARG },
    { "l", PECC_OPTION_l, PECC_OPTION_HAS_ARG },
    { "bench", PECC_OPTION_bench, 0 },
    { "g", PECC_OPTION_g, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "c", PECC_OPTION_c, 0 },
    { "dumpmachine", PECC_OPTION_dumpmachine, 0},
    { "dumpversion", PECC_OPTION_dumpversion, 0},
    { "d", PECC_OPTION_d, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "static", PECC_OPTION_static, 0 },
    { "std", PECC_OPTION_std, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "shared", PECC_OPTION_shared, 0 },
    { "soname", PECC_OPTION_soname, PECC_OPTION_HAS_ARG },
    { "o", PECC_OPTION_o, PECC_OPTION_HAS_ARG },
    { "pthread", PECC_OPTION_pthread, 0},
    { "rdynamic", PECC_OPTION_rdynamic, 0 },
    { "r", PECC_OPTION_r, 0 },
    { "Wl,", PECC_OPTION_Wl, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "Wp,", PECC_OPTION_Wp, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "W", PECC_OPTION_W, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "O", PECC_OPTION_O, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "m", PECC_OPTION_m, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "f", PECC_OPTION_f, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "isystem", PECC_OPTION_isystem, PECC_OPTION_HAS_ARG },
    { "idirafter", PECC_OPTION_idirafter, PECC_OPTION_HAS_ARG },
    { "iquote", PECC_OPTION_iquote, PECC_OPTION_HAS_ARG },
    { "include", PECC_OPTION_include, PECC_OPTION_HAS_ARG },
    { "nostdinc", PECC_OPTION_nostdinc, 0 },
    { "nostdlib", PECC_OPTION_nostdlib, 0 },
    { "print-search-dirs", PECC_OPTION_print_search_dirs, 0 },
    { "w", PECC_OPTION_w, 0 },
    { "E", PECC_OPTION_E, 0},
    { "M", PECC_OPTION_M, 0},
    { "MM", PECC_OPTION_MM, 0},
    { "MD", PECC_OPTION_MD, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "MMD", PECC_OPTION_MMD, PECC_OPTION_HAS_ARG | PECC_OPTION_NOSEP },
    { "MF", PECC_OPTION_MF, PECC_OPTION_HAS_ARG },
    { "MP", PECC_OPTION_MP, 0},
    { "MT", PECC_OPTION_MT, PECC_OPTION_HAS_ARG },
    { "x", PECC_OPTION_x, PECC_OPTION_HAS_ARG },
    { "-to-c", PECC_OPTION_to_c, 0 },
    /* pecctools */
    { "ar", PECC_OPTION_ar, 0},
    /* ignored (silently, except after -Wunsupported) */
    { "arch", 0, PECC_OPTION_HAS_ARG},
    { "C", 0, 0 },
    { "-param", 0, PECC_OPTION_HAS_ARG },
    { "pedantic", 0, 0 },
    { "pie", 0, 0 },
    { "no-pie", 0, 0 },
    { "pipe", 0, 0 },
    { "s", 0, 0 },
    { "traditional", 0, 0 },
    { NULL, 0, 0 },
};

typedef struct FlagDef {
    uint16_t offset;
    uint16_t flags;
    const char *name;
} FlagDef;

#define WD_ALL    0x0001 /* warning is activated when using -Wall */
#define FD_INVERT 0x0002 /* invert value before storing */

static const FlagDef options_W[] = {
    { offsetof(PECCState, warn_all), WD_ALL, "all" },
    { offsetof(PECCState, warn_error), 0, "error" },
    { offsetof(PECCState, warn_write_strings), 0, "write-strings" },
    { offsetof(PECCState, warn_unsupported), 0, "unsupported" },
    { offsetof(PECCState, warn_implicit_function_declaration), WD_ALL, "implicit-function-declaration" },
    { offsetof(PECCState, warn_discarded_qualifiers), WD_ALL, "discarded-qualifiers" },
    { 0, 0, NULL }
};

static const FlagDef options_f[] = {
    { offsetof(PECCState, char_is_unsigned), 0, "unsigned-char" },
    { offsetof(PECCState, char_is_unsigned), FD_INVERT, "signed-char" },
    { offsetof(PECCState, nocommon), FD_INVERT, "common" },
    { offsetof(PECCState, leading_underscore), 0, "leading-underscore" },
    { offsetof(PECCState, nobuiltin), FD_INVERT, "builtin" },
    { offsetof(PECCState, ms_extensions), 0, "ms-extensions" },
    { offsetof(PECCState, dollars_in_identifiers), 0, "dollars-in-identifiers" },
    { offsetof(PECCState, reverse_funcargs), 0, "reverse-funcargs" },
    { offsetof(PECCState, gnu89_inline), 0, "gnu89-inline" },
    { offsetof(PECCState, unwind_tables), 0, "asynchronous-unwind-tables" },
    { offsetof(PECCState, function_sections), 0, "function-sections" },
    { offsetof(PECCState, data_sections), 0, "data-sections" },
    { offsetof(PECCState, check_bounds), 0, "check-bounds" },
    { offsetof(PECCState, check_undefined), 0, "check-undefined" },
    { offsetof(PECCState, check_overflow), 0, "check-overflow" },
    { 0, 0, NULL }
};

static const FlagDef options_m[] = {
    { offsetof(PECCState, ms_bitfields), 0, "ms-bitfields" },
#ifdef PECC_TARGET_X86_64
    { offsetof(PECCState, nosse), FD_INVERT, "sse" },
    { offsetof(PECCState, nosse), 0, "general-regs-only" },
#endif
    { 0, 0, NULL }
};

static int set_flag(PECCState *s, const FlagDef *flags, const char *name)
{
    int value, mask, ret;
    const FlagDef *p;
    const char *r;
    unsigned char *f;

    r = name, value = !strstart("no-", &r), mask = 0;

    /* when called with options_W, look for -W[no-]error=<option> */
    if ((flags->flags & WD_ALL) && strstart("error=", &r))
        value = value ? WARN_ON|WARN_ERR : WARN_NOE, mask = WARN_ON;

    for (ret = -1, p = flags; p->name; ++p) {
        if (ret) {
            if (strcmp(r, p->name))
                continue;
        } else {
            if (0 == (p->flags & WD_ALL))
                continue;
        }

        f = (unsigned char *)s + p->offset;
        *f = (*f & mask) | (value ^ !!(p->flags & FD_INVERT));

        if (ret) {
            ret = 0;
            if (strcmp(r, "all"))
                break;
        }
    }
    return ret;
}

/* pecc: -f[no-]stack-protector[-strong|-all|-explicit] and
   -mstack-protector-guard=tls|global, gcc's options
   (the stack protector); the last one given counts. 1 if it was one, 0 if
   not, -1 on an error */
static int ssp_option(PECCState *s1, const char *opt, int f)
{
    static const char *const modes[] = {
        "", "-strong", "-all", "-explicit"
    };
    static const unsigned char vals[] = {
        SSP_DEFAULT, SSP_STRONG, SSP_ALL, SSP_EXPLICIT
    };
    const char *r = opt;
    int i, no;

    if (!f) {
        if (!strstart("stack-protector-guard=", &r))
            return 0;
        if (!strcmp(r, "tls") || !strcmp(r, "global")) {
            s1->ssp_global = !strcmp(r, "global");
            return 1;
        }
        return pecc_error_noabort("-mstack-protector-guard=%s: tls or global", r);
    }
    no = strstart("no-", &r);
    if (!strstart("stack-protector", &r))
        return 0;
    for (i = 0; i < 4; i++)
        if (!strcmp(r, modes[i]))
            break;
    if (i == 4)
        return 0;
#ifndef PECC_TARGET_X86_64
    if (!no)
        return pecc_error_noabort("-f%s: x86_64 only", opt);
#endif
    s1->ssp = no ? 0 : vals[i];
    return 1;
}

static const char dumpmachine_str[] =
/* this is a best guess, please refine as necessary */
#if defined PECC_TARGET_X86_64
    "x86_64-pc"
#elif defined PECC_TARGET_ARM64
    "aarch64"
#endif
    "-"
#if CONFIG_PECC_MUSL
    "linux-musl"
#else
    "linux-gnu"
#endif
;

/* insert args from 'p' (separated by sep or ' ') into argv at position 'optind' */
static void insert_args(PECCState *s1, char ***pargv, int *pargc, int optind, const char *p, int sep)
{
    int argc = 0;
    char **argv = NULL;
    int i;
    for (i = 0; i < *pargc; ++i)
        if (i == optind)
            dynarray_split(&argv, &argc, p, sep);
        else
            dynarray_add(&argv, &argc, (*pargv)[i] /* (pecc_set_options has no name) */
                         ? pecc_strdup((*pargv)[i]) : NULL);
    dynarray_reset(&s1->argv, &s1->argc);
    *pargc = s1->argc = argc;
    *pargv = s1->argv = argv;
}

static void args_parser_add_file(PECCState *s, const char* filename, int filetype)
{
    struct filespec *f = pecc_malloc(sizeof *f + strlen(filename));
    f->type = filetype;
    strcpy(f->name, filename);
    dynarray_add(&s->files, &s->nb_files, f);
    if (filetype & AFF_TYPE_LIB)
        ++s->nb_libraries;
}

/* using * to argc/argv to let "pecc -ar" benefit from @listfile expansion */
PUB_FUNC int pecc_parse_args(PECCState *s, int *pargc, char ***pargv)
{
    PECCState *s1 = s;
    const PECCOption *popt;
    const char *optarg, *r;
    int optind = 1, empty = 1, x;
    char **argv = *pargv;
    int argc = *pargc;

    s->link_optind = s->link_argc;

    while (optind < argc) {
        r = argv[optind];
        if (r[0] == '@' && r[1] != '\0') { /* read @listfile */
            FILE *fp; char *p;
            fp = fopen(++r, "rb");
            if (!fp)
                return pecc_error_noabort("listfile '%s' not found", r);
            p = pecc_load_text(fp);
            insert_args(s1, &argv, &argc, optind, p, 0);
            fclose(fp), pecc_free(p);
            continue;
        }
        optind++;
        if (r[0] != '-' || r[1] == '\0') { /* file or '-' (stdin) */
            args_parser_add_file(s, r, s->filetype);
            empty = 0;
            continue;
        }
        if (r[1] == '-' && r[2] == '\0') /* -- */
            continue;

        /* find option in table */
        for (popt = pecc_options; ; ++popt) {
            const char *p1 = popt->name;
            const char *r1 = r + 1;
            if (p1 == NULL)
                return pecc_error_noabort("invalid option -- '%s'", r);
            if (!strstart(p1, &r1))
                continue;
            optarg = r1;
            if (popt->flags & PECC_OPTION_HAS_ARG) {
                if (*r1 == '\0' && !(popt->flags & PECC_OPTION_NOSEP)) {
                    if (optind >= argc)
                        return pecc_error_noabort("argument to '%s' is missing", r);
                    optarg = argv[optind++];
                }
            } else if (*r1 != '\0')
                continue;
            break;
        }

        switch (popt->index) {
        case PECC_OPTION_I:
            pecc_add_include_path(s, optarg);
            break;
        case PECC_OPTION_D:
            pecc_define_symbol(s, optarg, NULL);
            break;
        case PECC_OPTION_U:
            pecc_undefine_symbol(s, optarg);
            break;
        case PECC_OPTION_L:
            pecc_add_library_path(s, optarg);
            break;
        case PECC_OPTION_B:
            /* set pecc utilities path (mainly for pecc development) */
            pecc_set_lib_path(s, optarg);
            continue;
        case PECC_OPTION_l:
            args_parser_add_file(s, optarg, AFF_TYPE_LIB | (s->filetype & ~AFF_TYPE_MASK));
            break;
        case PECC_OPTION_pthread:
            s->option_pthread = 1;
            break;
        case PECC_OPTION_bench:
            s->do_bench = 1;
            break;
        case PECC_OPTION_g:
            s->do_debug = 2;
            s->dwarf = DEFAULT_DWARF_VERSION;
        g_redo:
            if (strstart("dwarf", &optarg)) {
                s->dwarf = (*optarg) ? (0 - atoi(optarg)) : DEFAULT_DWARF_VERSION;
            } else if (isnum(*optarg)) {
                x = *optarg++ - '0';
                /* -g0 = no info, -g1 = lines/functions only, -g2 = full info */
                s->do_debug = x > 2 ? 2 : x;
                goto g_redo;
            }
            break;
        case PECC_OPTION_c:
            x = PECC_OUTPUT_OBJ;
        set_output_type:
            if (s->output_type)
                pecc_warning("-%s: overriding compiler action already specified", popt->name);
            s->output_type = x;
            break;
        case PECC_OPTION_d:
            if (*optarg == 'D')
                s->dflag = 3;
            else if (*optarg == 'M')
                s->dflag = 7;
            else if (*optarg == 't')
                s->dflag = 16;
            else if (isnum(*optarg))
                g_debug |= atoi(optarg);
            else
                goto unsupported_option;
            break;
        case PECC_OPTION_static:
            s->static_link = 1;
            break;
        case PECC_OPTION_std:
            if (!strcmp(optarg, "=c99") || !strcmp(optarg, "=gnu99"))
                s->cversion = 199901;
            else if (!strcmp(optarg, "=c11") || !strcmp(optarg, "=gnu11"))
                s->cversion = 201112;
            else if (!strcmp(optarg, "=c17") || !strcmp(optarg, "=gnu17")
                     || !strcmp(optarg, "=c18") || !strcmp(optarg, "=gnu18"))
                s->cversion = 201710;
            else if (!strcmp(optarg, "=c23") || !strcmp(optarg, "=gnu23")
                     || !strcmp(optarg, "=c2x") || !strcmp(optarg, "=gnu2x"))
                s->cversion = 202311;
            break;
        case PECC_OPTION_shared:
            x = PECC_OUTPUT_DLL;
            goto set_output_type;
        case PECC_OPTION_soname:
            pecc_set_str(&s->soname, optarg);
            break;
        case PECC_OPTION_o:
            if (s->outfile) {
                pecc_warning("multiple -o option");
            }
            pecc_set_str(&s->outfile, optarg);
            break;
        case PECC_OPTION_r:
            /* generate a .o merging several output files */
            s->option_r = 1;
            x = PECC_OUTPUT_OBJ;
            goto set_output_type;
        case PECC_OPTION_isystem:
            pecc_add_sysinclude_path(s, optarg);
            break;
        case PECC_OPTION_idirafter:
            pecc_split_path(s, &s->after_include_paths,
                           &s->nb_after_include_paths, optarg);
            break;
        case PECC_OPTION_iquote:
            pecc_split_path(s, &s->quote_include_paths,
                           &s->nb_quote_include_paths, optarg);
            break;
        case PECC_OPTION_include:
            cstr_printf(&s->cmdline_incl, "#include \"%s\"\n", optarg);
            break;
        case PECC_OPTION_nostdinc:
            s->nostdinc = 1;
            break;
        case PECC_OPTION_nostdlib:
            s->nostdlib = 1;
            break;
        case PECC_OPTION_v:
            do ++s->verbose; while (*optarg++ == 'v');
            continue;
        case PECC_OPTION_f:
            /* pecc: -ffp-contract=fast, on or off */
            if (!strncmp(optarg, "fp-contract=", 12)) {
                if (!strcmp(optarg + 12, "fast") || !strcmp(optarg + 12, "on"))
                    s->fp_contract = 1;
                else if (!strcmp(optarg + 12, "off"))
                    s->fp_contract = 0;
                else
                    goto unsupported_option;
                break;
            }
            x = pecc_opt_option(s, optarg); /* -f[no-]opt-... (peccopt.c) */
            if (x < 0)
                return -1;
            if (x > 0)
                break;
            x = ssp_option(s, optarg, 1); /* pecc */
            if (x < 0)
                return -1;
            if (x > 0)
                break;
            if (set_flag(s, options_f, optarg) < 0)
                goto unsupported_option;
            break;
        case PECC_OPTION_m:
            x = ssp_option(s, optarg, 0); /* pecc */
            if (x < 0)
                return -1;
            if (x > 0)
                break;
#ifdef PECC_TARGET_X86_64
            /* pecc: -march=x86-64-v3 or a CPU sets the level (the
               extensions of -m options kept), -mssse3, -msse4.1,
               -mavx2, ... add theirs, -mno-avx2, ... take them away
               (peccvec.c); -mtune= is taken */
            if (!strncmp(optarg, "tune=", 5))
                break;
            if (!strncmp(optarg, "prefer-vector-width=", 20)) {
                /* (the widest vector the loop vectorizer uses: 512 at
                   x86-64-v4 without it) */
                x = !strcmp(optarg + 20, "none") ? 0 : atoi(optarg + 20);
                if (x != 0 && x != 128 && x != 256 && x != 512)
                    return pecc_error_noabort("-mprefer-vector-width= takes none, 128, 256 or 512");
                s->vec_width = x;
                break;
            }
            x = vec_isa_option(s, optarg);
            if (x < 0)
                return -1;
            if (x > 0)
                break;
#endif
            if (set_flag(s, options_m, optarg) < 0) {
                /* -m64 is what every target is; there is no -m32 */
                if (strcmp(optarg, "64"))
                    goto unsupported_option;
                continue;
            }
            break;
        case PECC_OPTION_W:
            if (optarg[0] && set_flag(s, options_W, optarg) < 0)
                goto unsupported_option;
            break;
        case PECC_OPTION_w:
            s->warn_none = 1;
            break;
        case PECC_OPTION_rdynamic:
            s->rdynamic = 1;
            break;
        case PECC_OPTION_Wl:
            if (pecc_set_linker(s, optarg) < 0)
                return -1;
            break;
        case PECC_OPTION_Wp:
            if (argv[0]) /* not with pecc_set_options() */
                insert_args(s, &argv, &argc, --optind, optarg, ',');
            break;
        case PECC_OPTION_E:
            x = PECC_OUTPUT_PREPROCESS;
            goto set_output_type;
        case PECC_OPTION_P:
            s->Pflag = atoi(optarg) + 1;
            break;

        case PECC_OPTION_M:
            s->include_sys_deps = 1;
            // fall through
        case PECC_OPTION_MM:
            s->just_deps = 1;
            s->gen_deps = 1;
            if (!s->deps_outfile)
                pecc_set_str(&s->deps_outfile, "-");
            break;
        case PECC_OPTION_MD:
            s->include_sys_deps = 1;
            // fall through
        case PECC_OPTION_MMD:
            s->gen_deps = 1;
            /* usually, only "-MMD" is used */
            /* but the Linux Kernel uses "-MMD,depfile" */
            if (*optarg != ',')
                break;
            ++optarg;
            // fall through
        case PECC_OPTION_MF:
            pecc_set_str(&s->deps_outfile, optarg);
            break;
        case PECC_OPTION_MP:
            s->gen_phony_deps = 1;
            break;
        case PECC_OPTION_MT:
            pecc_set_str(&s->deps_target, optarg);
            break;
        case PECC_OPTION_to_c:
            s->to_c = 1;
            break;

        case PECC_OPTION_dumpmachine:
            printf("%s\n", dumpmachine_str);
            exit(0);
        case PECC_OPTION_dumpversion:
            printf ("%s\n", PECC_VERSION);
            exit(0);

        case PECC_OPTION_x:
            x = 0;
            if (!strcmp(optarg, "pc"))
                x = AFF_TYPE_PC;
            else if (*optarg == 'c')
                x = AFF_TYPE_C;
            else if (*optarg == 'a')
                x = AFF_TYPE_ASMPP;
            else if (*optarg == 'b')
                x = AFF_TYPE_BIN;
            else if (*optarg == 'n')
                x = AFF_TYPE_NONE;
            else
                pecc_warning("unsupported language '%s'", optarg);
            s->filetype = x | (s->filetype & ~AFF_TYPE_MASK);
            break;
        case PECC_OPTION_O:
            /* -O and -Og are -O1; -Os, -Ofast and the like -O2 for now
               (pecc: peccopt.c's levels) */
            s->optimize = isnum(optarg[0]) ? optarg[0]-'0'
                        : optarg[0] == 0 || optarg[0] == 'g' ? 1 : 2;
            break;
        case PECC_OPTION_HELP:
            x = OPT_HELP;
            goto extra_action;
        case PECC_OPTION_HELP2:
            x = OPT_HELP2;
            goto extra_action;
        case PECC_OPTION_print_search_dirs:
            x = OPT_PRINT_DIRS;
            goto extra_action;
        case PECC_OPTION_ar:
            x = OPT_AR;
        extra_action:
            if (NULL == argv[0]) /* from pecc_set_options() */
                return -1;
            if (!empty && x)
                return pecc_error_noabort("cannot parse %s here", r);
            --optind;
            *pargc = argc - optind;
            *pargv = argv + optind;
            return x;
        default:
unsupported_option:
            pecc_warning_c(warn_unsupported)("unsupported option '%s'", r);
            break;
        }
        empty = 0;
    }
    if (s->link_optind < s->link_argc)
        return pecc_error_noabort("argument to '-Wl,%s' is missing", s->link_argv[s->link_optind]);
    if (!empty)
        return 0;
    if (s->verbose == 2)
        return OPT_PRINT_DIRS;
    if (s->verbose)
        return OPT_V;
    return OPT_HELP;
}

LIBPECCAPI int pecc_set_options(PECCState *s, const char *r)
{
    char **argv = NULL;
    int argc = 0, ret;
    dynarray_add(&argv, &argc, 0);
    dynarray_split(&argv, &argc, r, 0);
    ret = pecc_parse_args(s, &argc, &argv);
    dynarray_reset(&argv, &argc);
    return ret;
}

PUB_FUNC void pecc_print_stats(PECCState *s1, unsigned total_time)
{
    if (!total_time)
        total_time = 1;
    fprintf(stderr, "# %d idents, %d lines, %u bytes\n"
                    "# %0.3f s, %u lines/s, %0.1f MB/s\n",
           total_idents, total_lines, total_bytes,
           (double)total_time/1000,
           (unsigned)total_lines*1000/total_time,
           (double)total_bytes/1000/total_time);
    fprintf(stderr, "# text %u, data.rw %u, data.ro %u, bss %u bytes\n",
           s1->total_output[0],
           s1->total_output[1],
           s1->total_output[2],
           s1->total_output[3]
           );
#ifdef MEM_DEBUG
    fprintf(stderr, "# memory usage");
    fprintf(stderr, " %d max (bytes)\n", mem_max_size);
#endif
}
