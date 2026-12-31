/* Tokens of preprocessed C (pc.h). The `# N "file"` and `#line` markers
 * set each token's file and line; #pragma lines are kept, verbatim, before
 * the token that follows them. In header mode (a .ph read as written, not
 * preprocessed) every #-line is kept so. */
#include "pc.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

struct tok *toks;
int ntoks;
static int cap;

const char *K_owned, *K_borrow, *K_mut, *K_move, *K_Slice, *K_len,
    *K_subslice, *K_Option, *K_unsafe, *K_safe, *K_alloc, *K_alloc_slice,
    *K_release, *K_from_raw, *K_copy, *K_shared, *K_weak, *K_Mutex, *K_Atomic, *K_LockGuard,
    *K_load, *K_store, *K_swap, *K_compare_swap, *K_fetch_add, *K_fetch_sub, *K_fetch_and,
    *K_fetch_or, *K_fetch_xor, *K_Condvar, *K_Thread, *K_lock, *K_unlock, *K_wait, *K_signal,
    *K_broadcast, *K_spawn, *K_join, *K_share, *K_compare, *K_find, *K_saturate;

bool is_pc_file(const char *name)
{
    size_t n = strlen(name);
    return n > 3 && name[n - 3] == '.' && name[n - 2] == 'p' &&
           (name[n - 1] == 'c' || name[n - 1] == 'h');
}

bool is_kw(const struct tok *t, const char *kw)
{
    return t->pc && t->kind == T_IDENT && t->text == kw;
}

bool is_p(const struct tok *t, const char *p)
{
    return (t->kind == T_PUNCT || t->kind == T_IDENT) && strcmp(t->text, p) == 0;
}

static void keywords(void)
{
    static bool done;
    if (done)
        return;
    done = true;
#define K(x) K_##x = intern(#x, strlen(#x))
    K(owned); K(borrow); K(mut); K(move); K(Slice); K(len); K(subslice);
    K(Option); K(unsafe); K(safe); K(alloc); K(alloc_slice); K(release);
    K(from_raw); K(copy); K(shared); K(weak); K(Mutex); K(Atomic); K(LockGuard);
    K(load); K(store); K(swap); K(compare_swap); K(fetch_add); K(fetch_sub); K(fetch_and);
    K(fetch_or); K(fetch_xor); K(Condvar); K(Thread); K(lock); K(unlock); K(wait); K(signal);
    K(broadcast); K(spawn); K(join); K(share); K(compare); K(find); K(saturate);
#undef K
}

static const char *puncts[] = {
    "...", "<<=", ">>=", "->", "++", "--", "<<", ">>", "<=", ">=", "==",
    "!=", "&&", "||", "*=", "/=", "%=", "+=", "-=", "&=", "^=", "|=", "##",
    "::", NULL
};

static struct tok *push(void)
{
    if (ntoks == cap) {
        cap = cap ? cap * 2 : 4096;
        struct tok *n = realloc(toks, (size_t)cap * sizeof *toks);
        if (!n)
            fatal("out of memory");
        toks = n;
    }
    struct tok *t = &toks[ntoks++];
    memset(t, 0, sizeof *t);
    return t;
}

/* `# 12 "file" 1 3` or `#line 12 "file"`: the next line is line 12 of file; *flag is 1 at the start of an included
 * file, 2 back in the file that included one, 0 for a #line */
static bool marker(const char *p, const char *end, int *line, const char **file, int *flag)
{
    *flag = 0;
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    if (end - p >= 4 && strncmp(p, "line", 4) == 0 && (p[4] == ' ' || p[4] == '\t')) {
        p += 4;
        while (p < end && (*p == ' ' || *p == '\t'))
            p++;
    }
    if (p >= end || !isdigit((unsigned char)*p))
        return false;
    *line = (int)strtol(p, NULL, 10);
    while (p < end && isdigit((unsigned char)*p))
        p++;
    while (p < end && (*p == ' ' || *p == '\t'))
        p++;
    if (p < end && *p == '"') {
        const char *s = ++p;
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end)
                p++;
            p++;
        }
        *file = intern(s, (size_t)(p - s));
        if (end - p > 2 && (p[2] == '1' || p[2] == '2'))
            *flag = p[2] - '0';
    }
    return true;
}

/* The files being included, by name, and whether each is Personal C. A `#line 7 "scan.y"` in a .pc names where its
 * lines were made from: they are checked as before, so what the name ends in decides only for a file of its own. */
static struct from { struct from *up; const char *file; bool pc; } *from;

static bool pc_after(int flag, const char *before, bool pc, const char *file)
{
    if (flag == 1) {
        struct from *f = xalloc(sizeof *f);
        *f = (struct from){ from, before, pc };
        from = f;
        return is_pc_file(file);
    }
    if (flag == 0)
        return pc || is_pc_file(file);
    for (struct from *f = from; f; f = f->up)
        if (f->file == file) {
            from = f->up;
            return f->pc;
        }
    return is_pc_file(file);
}

void lex(const char *text, const char *file, bool header)
{
    ntoks = 0;
    from = NULL;
    keywords();
    const char *p = text;
    const char *cur_file = intern(file, strlen(file));
    bool cur_pc = header || is_pc_file(cur_file);
    int line = 1;
    const char *line_start = p;
    bool bol = true, space = false;
    char *dirs = NULL;          /* directives waiting for the next token */
    size_t ndirs = 0;

    for (;;) {
        if (*p == '\n') {
            p++;
            line++;
            line_start = p;
            bol = true;
            space = true;
            continue;
        }
        if (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\f' || *p == '\v') {
            p++;
            space = true;
            continue;
        }
        if (p[0] == '\\' && p[1] == '\n') {
            p += 2;
            line++;
            line_start = p;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            if (!e)
                fatal("%s:%d: unterminated comment", cur_file, line);
            for (; p < e; p++)
                if (*p == '\n') {
                    line++;
                    line_start = p + 1;
                }
            p = e + 2;
            space = true;
            continue;
        }
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n')
                p++;
            space = true;
            continue;
        }
        if (bol && *p == '#') {
            const char *s = p, *e = p;
            for (;;) {      /* the line, with its continuations */
                while (*e && *e != '\n')
                    e++;
                if (e > s && e[-1] == '\\' && *e) {
                    e++;
                    line++;
                    continue;
                }
                break;
            }
            int nl, flag;
            const char *nf = cur_file;
            if (!header && marker(p + 1, e, &nl, &nf, &flag)) {
                cur_pc = pc_after(flag, cur_file, cur_pc, nf);
                cur_file = nf;
                line = nl - 1;      /* the newline that ends the marker makes it nl */
            } else {
                size_t n = (size_t)(e - s);
                dirs = realloc(dirs, ndirs + n + 2);
                if (!dirs)
                    fatal("out of memory");
                memcpy(dirs + ndirs, s, n);
                ndirs += n;
                dirs[ndirs++] = '\n';
                dirs[ndirs] = 0;
            }
            p = e;
            continue;
        }

        struct tok *t = push();
        t->file = cur_file;
        t->line = line;
        t->col = (int)(p - line_start) + 1;
        t->pc = cur_pc;
        t->space = space;
        if (ndirs) {
            t->directives = xstrndup(dirs, ndirs);
            ndirs = 0;
        }
        bol = false;
        space = false;
        if (!*p) {
            t->kind = T_EOF;
            t->text = "";
            break;
        }
        const char *s = p;
        if (isalpha((unsigned char)*p) || *p == '_' || *p == '$') {
            while (isalnum((unsigned char)*p) || *p == '_' || *p == '$')
                p++;
            if ((*p == '"' || *p == '\'') &&
                ((p - s == 1 && (*s == 'L' || *s == 'u' || *s == 'U')) ||
                 (p - s == 2 && s[0] == 'u' && s[1] == '8')))
                goto quoted;
            t->kind = T_IDENT;
        } else if (isdigit((unsigned char)*p) || (*p == '.' && isdigit((unsigned char)p[1]))) {
            for (;;) {
                if ((*p == 'e' || *p == 'E' || *p == 'p' || *p == 'P') &&
                    (p[1] == '+' || p[1] == '-'))
                    p += 2;
                else if (isalnum((unsigned char)*p) || *p == '.' || *p == '_' ||
                         (*p == '\'' && isalnum((unsigned char)p[1])))
                    p++;
                else
                    break;
            }
            t->kind = T_NUM;
        } else if (*p == '"' || *p == '\'') {
        quoted:;
            char q = *p++;
            while (*p && *p != q) {
                if (*p == '\n')
                    fatal("%s:%d: unterminated %s", cur_file, line,
                          q == '"' ? "string" : "character constant");
                if (*p == '\\' && p[1] && *++p == '\n') {      /* it goes on on the next line */
                    line++;
                    line_start = p + 1;
                }
                p++;
            }
            if (!*p)
                fatal("%s:%d: unterminated quote", cur_file, line);
            p++;
            t->kind = q == '"' ? T_STR : T_CHAR;
        } else {
            t->kind = T_PUNCT;
            int i;
            for (i = 0; puncts[i]; i++)
                if (strncmp(p, puncts[i], strlen(puncts[i])) == 0)
                    break;
            p += puncts[i] ? strlen(puncts[i]) : 1;
        }
        t->text = intern(s, (size_t)(p - s));
    }
    free(dirs);
}
