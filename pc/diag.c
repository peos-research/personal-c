/* pecc's messages (pc.h), laid out as Rust's compiler lays out its own:
 *
 *   error: 'p2' is used after it was moved
 *     --> 3.pc:21:11
 *      |
 *   19 |   f2(move(p2));
 *      |      -------- 'p2' was moved here
 *   20 |
 *   21 |   release(p2);
 *      |           ^^ used here after the move
 *      |
 *      = help: assign it again before using it, or lend it (a borrow) instead
 *
 * error_at starts a message; diag_label, diag_span, diag_help, diag_note
 * and note_at add to it until the next one starts (or diag_flush). The
 * source lines are read again from the files the line markers name, and
 * shown for Personal C files (.pc, .ph) only: a C header's text is the
 * host's and says little. A token the preprocessor moved (a macro's
 * expansion) is looked for on its line; not found, the line is shown
 * without an underline. */
#include "pc.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

int pc_errors;
bool pc_quiet;

struct span {
    const char *file;
    int line, col;              /* col: 1-based, as the token says */
    int len;                    /* bytes underlined; 0: the token's own */
    const char *text;           /* the token's */
    const char *last_text;      /* diag_span: the last token's, on the same line */
    int last_col;
    const char *label;          /* NULL: none */
    bool primary;
};

static struct {
    bool open;
    const char *kind;           /* "error" */
    const char *title;
    struct span spans[16];
    int nspans;
    const char *extra[16];      /* "help: ..." and "note: ..." lines */
    int nextra;
} d;

static const char *vfmt(const char *f, va_list ap)
{
    va_list aq;
    va_copy(aq, ap);
    int n = vsnprintf(NULL, 0, f, aq);
    va_end(aq);
    char *s = xalloc((size_t)n + 1);
    vsnprintf(s, (size_t)n + 1, f, ap);
    return s;
}

/* --- source lines ------------------------------------------------------------ */
static struct srcfile {
    const char *name;           /* interned */
    char *text;                 /* NULL: could not be read */
    const char **lines;         /* each NUL-terminated (the text cut at its newlines) */
    int nlines;
    struct srcfile *next;
} *srcfiles;

static struct srcfile *source(const char *name)
{
    for (struct srcfile *s = srcfiles; s; s = s->next)
        if (s->name == name)
            return s;
    struct srcfile *s = xalloc(sizeof *s);
    s->name = name;
    s->next = srcfiles;
    srcfiles = s;
    FILE *f = name[0] && name[0] != '<' ? fopen(name, "rb") : NULL;
    if (!f)
        return s;
    size_t cap = 65536, n = 0;
    char *buf = malloc(cap);
    for (;;) {
        if (buf && n + 4096 > cap)
            buf = realloc(buf, cap *= 2);
        if (!buf) {
            fclose(f);
            return s;
        }
        size_t r = fread(buf + n, 1, cap - n - 1, f);
        if (!r)
            break;
        n += r;
    }
    fclose(f);
    buf[n] = 0;
    s->text = buf;
    int nl = 1;
    for (size_t i = 0; i < n; i++)
        nl += buf[i] == '\n';
    s->lines = xalloc((size_t)nl * sizeof *s->lines);
    char *p = buf;
    for (;;) {
        s->lines[s->nlines++] = p;
        char *e = strchr(p, '\n');
        if (!e)
            break;
        if (e > p && e[-1] == '\r')
            e[-1] = 0;
        *e = 0;
        p = e + 1;
    }
    return s;
}

static const char *src_line(const char *file, int line)
{
    if (!is_pc_file(file))
        return NULL;
    struct srcfile *s = source(file);
    return s->text && line >= 1 && line <= s->nlines ? s->lines[line - 1] : NULL;
}

static bool ident_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/* where text is on the line: at col if it is there; else, when col is at a
 * name, that name (a macro the token came from: NULL for its '('), or with
 * `inside` in a name, that whole name (a preprocessor that writes an
 * expansion in place, as pecc's, puts a span's first token inside it); else
 * its first occurrence (a whole word for a name) from `from`. -1: not on
 * it. *len: how many bytes to underline */
static int find_on(const char *l, const char *text, int col, int from, bool inside, int *len)
{
    size_t n = strlen(text), ll = strlen(l);
    *len = (int)n;
    if (!n)
        return col - 1 <= (int)ll ? col - 1 : (int)ll;
    if (col >= 1 && (size_t)col - 1 + n <= ll && !strncmp(l + col - 1, text, n))
        return col - 1;
    if (col >= 1 && (size_t)col <= ll && ident_char(l[col - 1]) && (inside || col == 1 || !ident_char(l[col - 2]))) {
        int a = col - 1, e = col - 1;
        while (a > 0 && ident_char(l[a - 1]))
            a--;
        while (ident_char(l[e]))
            e++;
        if (!(l[a] >= '0' && l[a] <= '9')) {
            *len = e - a;
            return a;
        }
    }
    bool word = ident_char(text[0]);
    for (const char *p = l + from; (p = strstr(p, text)); p++)
        if (!word || ((p == l || !ident_char(p[-1])) && !ident_char(p[n])))
            return (int)(p - l);
    return -1;
}

/* the column a byte offset is shown at: a tab is 4 spaces (as the line is
 * shown), a UTF-8 sequence one column */
static int shown_col(const char *l, int off)
{
    int c = 0;
    for (int i = 0; i < off && l[i]; i++)
        if (l[i] == '\t')
            c += 4;
        else if (((unsigned char)l[i] & 0xc0) != 0x80)
            c++;
    return c;
}

static void show_line(int gw, int line, const char *l)
{
    fprintf(stderr, "%*d |%s", gw, line, *l ? " " : "");
    for (; *l; l++)
        if (*l == '\t')
            fputs("    ", stderr);
        else
            fputc(*l, stderr);
    fputc('\n', stderr);
}

/* --- rendering ---------------------------------------------------------------- */
static int digits(int n)
{
    int k = 1;
    while (n >= 10)
        n /= 10, k++;
    return k;
}

/* where a span's underline goes on its line: [*from, *to) bytes; false: not found */
static bool locate(const struct span *s, const char *l, int *from, int *to)
{
    int n, a = find_on(l, s->text, s->col, 0, true, &n);
    if (a < 0)
        return false;
    int b = a + n;
    if (s->last_text) {
        int z = find_on(l, s->last_text, s->last_col, b, false, &n);
        if (z >= a)
            b = z + n;
    }
    if (b == a)
        b = a + 1;              /* the end of the file, or of a line */
    *from = a;
    *to = b;
    return true;
}

static void underline(int gw, const char *l, const struct span *s)
{
    int a, b;
    if (!locate(s, l, &a, &b)) {
        /* not found on the line: its column, a guess, or none */
        if (s->col >= 1 && (size_t)s->col <= strlen(l)) {
            a = s->col - 1;
            b = a + 1;
        } else {
            if (s->label)
                fprintf(stderr, "%*s = %s\n", gw, "", s->label);
            return;
        }
    }
    int ca = shown_col(l, a), cb = shown_col(l, b);
    if (cb <= ca)
        cb = ca + 1;
    fprintf(stderr, "%*s | %*s", gw, "", ca, "");
    for (int i = ca; i < cb; i++)
        fputc(s->primary ? '^' : '-', stderr);
    if (s->label)
        fprintf(stderr, " %s", s->label);
    fputc('\n', stderr);
}

static int span_cmp(const void *x, const void *y)
{
    const struct span *a = *(const struct span *const *)x, *b = *(const struct span *const *)y;
    return a->line != b->line ? a->line - b->line : a->col - b->col;
}

/* the column the location line names: where the token really is */
static int real_col(const struct span *s)
{
    const char *l = src_line(s->file, s->line);
    int a, b;
    if (l && locate(s, l, &a, &b))
        return a + 1;
    return s->col;
}

/* one file's spans: the --> line, then the lines with their underlines */
static bool block(int gw, struct span **sp, int n)
{
    fprintf(stderr, "%*s--> %s:%d:%d\n", gw, "", sp[0]->file, sp[0]->line, real_col(sp[0]));
    bool shown = false;
    for (int i = 0; i < n && !shown; i++)
        shown = src_line(sp[i]->file, sp[i]->line) != NULL;
    if (!shown) {
        for (int i = 0; i < n; i++)
            if (sp[i]->label && (sp[i]->primary || i))
                fprintf(stderr, "%*s = %s%s\n", gw, "", sp[i]->primary ? "" : "note: ", sp[i]->label);
        return false;
    }
    fprintf(stderr, "%*s |\n", gw, "");
    qsort(sp, (size_t)n, sizeof *sp, span_cmp);
    int prev = 0;
    for (int i = 0; i < n; i++) {
        int line = sp[i]->line;
        if (line != prev) {
            if (prev && line == prev + 2 && src_line(sp[i]->file, prev + 1)) {
                show_line(gw, prev + 1, src_line(sp[i]->file, prev + 1));
            } else if (prev && line > prev + 2) {
                fprintf(stderr, "%*s...\n", gw > 2 ? gw - 2 : 0, "");
            }
            const char *l = src_line(sp[i]->file, line);
            if (l)
                show_line(gw, line, l);
            prev = line;
        }
        const char *l = src_line(sp[i]->file, line);
        if (l)
            underline(gw, l, sp[i]);
        else if (sp[i]->label)
            fprintf(stderr, "%*s = %s\n", gw, "", sp[i]->label);
    }
    return true;
}

void diag_reset(void)
{
    memset(&d, 0, sizeof d);
    pc_errors = 0;
    pc_quiet = false;
}

void diag_flush(void)
{
    if (!d.open)
        return;
    d.open = false;
    fprintf(stderr, "%s: %s\n", d.kind, d.title);
    /* the gutter: as wide as the largest line number shown */
    int gw = 1;
    for (int i = 0; i < d.nspans; i++)
        if (src_line(d.spans[i].file, d.spans[i].line) && digits(d.spans[i].line) > gw)
            gw = digits(d.spans[i].line);
    /* the primary span's file first, with every span in it; the others,
     * each file in a block of its own */
    struct span *sp[16];
    bool done[16] = { false }, shown = false;
    for (int i = 0; i < d.nspans; i++) {
        if (done[i])
            continue;
        int n = 0;
        for (int j = i; j < d.nspans; j++)
            if (!done[j] && d.spans[j].file == d.spans[i].file) {
                sp[n++] = &d.spans[j];
                done[j] = true;
            }
        if (i) {
            /* another file: its first label is its title */
            if (shown)
                fprintf(stderr, "%*s |\n", gw, "");
            fprintf(stderr, "note: %s\n", sp[0]->label ? sp[0]->label : "see here");
            sp[0]->label = NULL;
        }
        shown = block(gw, sp, n);
    }
    if (d.nextra) {
        if (shown)
            fprintf(stderr, "%*s |\n", gw, "");
        for (int i = 0; i < d.nextra; i++)
            fprintf(stderr, "%*s = %s\n", gw, "", d.extra[i]);
    }
    fputc('\n', stderr);
}

static void add_span(const struct tok *t, const char *label, bool primary)
{
    if (!t || d.nspans == 16)
        return;
    struct span *s = &d.spans[d.nspans++];
    memset(s, 0, sizeof *s);
    s->file = t->file;
    s->line = t->line;
    s->col = t->col;
    s->text = t->kind == T_EOF ? "" : t->text;
    s->label = label;
    s->primary = primary;
}

static void start(const struct tok *t, const char *kind, const char *title)
{
    diag_flush();
    d.open = true;
    d.kind = kind;
    d.title = title;
    d.nspans = d.nextra = 0;
    add_span(t, NULL, true);
}

void error_at(const struct tok *t, const char *f, ...)
{
    if (pc_quiet) {         /* and what is added to it is dropped too */
        diag_flush();
        return;
    }
    va_list ap;
    va_start(ap, f);
    start(t, "error", vfmt(f, ap));
    va_end(ap);
    pc_errors++;
}

void error_node(const struct node *e, const char *f, ...)
{
    if (pc_quiet) {
        diag_flush();
        return;
    }
    va_list ap;
    va_start(ap, f);
    start(&toks[e->first], "error", vfmt(f, ap));
    va_end(ap);
    diag_span(&toks[e->last]);
    pc_errors++;
}

void diag_span(const struct tok *last)
{
    if (!d.open || !d.nspans)
        return;
    struct span *s = &d.spans[0];
    if (last && last->file == s->file && last->line == s->line && last->col >= s->col &&
        last->kind != T_EOF) {
        s->last_text = last->text;
        s->last_col = last->col;
    }
}

void diag_label(const char *f, ...)
{
    if (!d.open || !d.nspans)
        return;
    va_list ap;
    va_start(ap, f);
    d.spans[0].label = vfmt(f, ap);
    va_end(ap);
}

static void extra(const char *kind, const char *f, va_list ap)
{
    if (!d.open || d.nextra == 16)
        return;
    d.extra[d.nextra++] = fmt("%s: %s", kind, vfmt(f, ap));
}

void diag_help(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    extra("help", f, ap);
    va_end(ap);
}

void diag_note(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    extra("note", f, ap);
    va_end(ap);
}

void note_at(const struct tok *t, const char *f, ...)
{
    if (pc_quiet || !d.open)
        return;
    va_list ap;
    va_start(ap, f);
    add_span(t, vfmt(f, ap), false);
    va_end(ap);
}

void fatal_at(const struct tok *t, const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    start(t, "error", vfmt(f, ap));
    va_end(ap);
    diag_flush();
    exit(1);
}

void fatal(const char *f, ...)
{
    diag_flush();
    va_list ap;
    va_start(ap, f);
    fprintf(stderr, "pecc: error: %s\n", vfmt(f, ap));
    va_end(ap);
    exit(1);
}

void warning(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    fprintf(stderr, "pecc: warning: %s\n", vfmt(f, ap));
    va_end(ap);
}

void diag_fatal(void)
{
    diag_flush();
    fprintf(stderr, "pecc: stopped at this error, nothing written\n");
    exit(1);
}
