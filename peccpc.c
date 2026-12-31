/* Personal C's front on one unit, for libpecc.c (pecc_pc_front, pecc.h):
 * a .pc's text, preprocessed by pecc into memory, checked and lowered to
 * plain C23 (pc/); a .ph as written made a .h for C callers. pecc compiles
 * that C (pecc -c FILE.pc) or writes it (pecc --to-c). The passes keep
 * their state in globals, set back before each unit. */
#include "pc/pc.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

int pecc_pc_front(const char *text, const char *name, int header, char **c, size_t *len);

/* the front frees nothing (pecc ends soon): no leak reports under ASan */
const char *__asan_default_options(void);
const char *__asan_default_options(void)
{       /* cover: only ASan's run time calls it, when pecc itself is built with -fsanitize=address elsewhere */
    return "detect_leaks=0";
}

void *xalloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p)
        fatal("out of memory");
    return p;
}

char *xstrndup(const char *s, size_t n)
{
    char *p = xalloc(n + 1);
    memcpy(p, s, n);
    return p;
}

const char *fmt(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    char probe[1];
    int n = vsnprintf(probe, sizeof probe, f, ap);
    va_end(ap);
    char *s = xalloc((size_t)n + 1);
    va_start(ap, f);
    vsnprintf(s, (size_t)n + 1, f, ap);
    va_end(ap);
    return s;
}

/* identifiers and punctuators, once each, so they compare by pointer */
static struct istr { struct istr *next; size_t n; char s[]; } *itab[16384];

const char *intern(const char *s, size_t n)
{
    unsigned h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (unsigned char)s[i]) * 16777619u;
    struct istr **b = &itab[h % 16384];
    for (struct istr *e = *b; e; e = e->next)
        if (e->n == n && memcmp(e->s, s, n) == 0)
            return e->s;
    struct istr *e = xalloc(sizeof *e + n + 1);
    e->n = n;
    memcpy(e->s, s, n);
    e->next = *b;
    *b = e;
    return e->s;
}

/* text: the unit as pecc -E writes it (its line markers say which lines
 * are Personal C), or a .ph as written (header); name: the file, for the
 * messages. 0 and the C in *c and *len, or the number of errors (their
 * messages written) */
int pecc_pc_front(const char *text, const char *name, int header, char **c, size_t *len)
{
    parse_reset();
    check_reset();
    types_reset();
    emit_reset();
    diag_reset();
    header_mode = header;
    lex(text, name, header_mode);
    if (!header_mode) {
        bool any = false;
        for (int i = 0; i < ntoks && !any; i++)
            any = toks[i].pc && toks[i].kind != T_EOF;
        if (!any) {
            warning("nothing in %s was checked: no line in it comes from a .pc or .ph file", name);
            warning("only Personal C lines are checked, and the line markers pecc -E writes say "
                    "which they are; give pecc the .pc itself, or what pecc -E made of it");
        }
    }
    parse_unit();
    if (header_mode)
        for (int u = 0; u < nunit; u++)
            if (unit[u]->kind == N_FUNC) {
                error_at(&toks[unit[u]->first], "a function body in a .ph");
                diag_label("a header declares; its .pc defines");
                diag_help("move the body into the .pc and leave its declaration here, ending in ';'");
            }
    if (!header_mode)
        check_unit();
    diag_flush();
    if (pc_errors) {
        fprintf(stderr, "pecc: %d error%s, nothing written\n", pc_errors, pc_errors > 1 ? "s" : "");
        return pc_errors;
    }
    if (header_mode)
        emit_header(c, len);
    else
        emit_unit(c, len);
    return 0;
}
