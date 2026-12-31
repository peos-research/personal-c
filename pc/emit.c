/* The output (pc.h): the input's tokens with the edits applied, on the
 * lines they came from (#line markers name the .pc and .ph lines, so the
 * C compiler's messages and the debugger point there), after a prelude;
 * each slice type's typedef before the first declaration that uses it and
 * its helpers at the end. */
#include "pc.h"

#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* --- edits ------------------------------------------------------------------------- */
struct edit *tok_edit(int t)
{
    if (!toks[t].edit)
        toks[t].edit = xalloc(sizeof(struct edit));
    return toks[t].edit;
}

int edit_of = 0, edit_ol = 1 << 30;

struct piece *piece_text(const char *text)
{
    struct piece *p = xalloc(sizeof *p);
    p->text = text;
    p->of = edit_of;
    p->ol = edit_ol;
    return p;
}

struct piece *piece_range(int first, int last)
{
    struct piece *p = xalloc(sizeof *p);
    p->first = first;
    p->last = last;
    p->of = edit_of;
    p->ol = edit_ol;
    return p;
}

struct piece *pieces(struct piece *a, ...)
{
    va_list ap;
    va_start(ap, a);
    struct piece *last = a;
    for (struct piece *p; (p = va_arg(ap, struct piece *));) {
        while (last->next)
            last = last->next;
        last->next = p;
    }
    va_end(ap);
    return a;
}

static struct piece *append(struct piece *list, struct piece *p)
{
    if (!list)
        return p;
    struct piece *l = list;
    while (l->next)
        l = l->next;
    l->next = p;
    return list;
}

/* an edit made outside check.c's nodes (parse.c's) belongs to its tokens */
static struct piece *own(struct piece *p, int first, int last)
{
    for (struct piece *q = p; q; q = q->next)
        if (q->of == 0 && q->ol == 1 << 30) {
            q->of = first;
            q->ol = last;
        }
    return p;
}

void edit_pre_pieces(int t, struct piece *p)
{
    struct edit *e = tok_edit(t);
    e->pre = append(own(p, t, t), e->pre);
}

void edit_pre(int t, const char *text) { edit_pre_pieces(t, piece_text(text)); }

void edit_post(int t, const char *text)
{
    edit_post_pieces(t, piece_text(text));
}

void edit_post_pieces(int t, struct piece *p)
{
    struct edit *e = tok_edit(t);
    e->post = append(e->post, own(p, t, t));
}

void pieces_blank(struct piece *p, int n)
{
    for (; p && n > 0; p = p->next, n--)
        p->text = "";
}

void edit_post_range(int t, int first, int last)
{
    struct edit *e = tok_edit(t);
    e->post = append(e->post, own(piece_range(first, last), t, t));
}

void edit_replace(int t, const char *text)
{
    struct edit *e = tok_edit(t);
    e->has_repl = true;
    e->repl = own(piece_text(text), t, t);
}

void edit_skip_pieces(int first, int last, struct piece *p)
{
    struct edit *e = tok_edit(first);
    struct skip *s = calloc(1, sizeof *s);
    s->to = last;
    s->p = own(p, first, last);
    s->next = e->skips;
    e->skips = s;
}

void edit_skip(int first, int last, const char *text)
{
    edit_skip_pieces(first, last, piece_text(text));
}

/* the files checks are in: each named once in the C, as pc_fN */
static const char **loc_files;
static int nloc_files;

const char *where(int t)
{
    const char *f = toks[t].file;
    int k = 0;
    while (k < nloc_files && strcmp(loc_files[k], f))
        k++;
    if (k == nloc_files) {
        loc_files = realloc(loc_files, (size_t)(nloc_files + 1) * sizeof *loc_files);
        loc_files[nloc_files++] = f;
    }
    /* line << 12 | column (columns past 4095 are 4095) as one number: a
     * check is tokens a compiler counts (pecc inlines small functions by
     * their tokens); the place as written in a comment, which is none */
    int line = toks[t].line, col = toks[t].col < 4095 ? toks[t].col : 4095;
    return fmt("pc_f%d, %uu /* %d:%d */", k, (unsigned)line << 12 | (unsigned)col, line, col);
}

/* --- slices used ------------------------------------------------------------------- */
struct slice_type {
    const char *name, *elem;
    const struct type *base;    /* the elements' type, where one may be written: a struct's owned fields go with it */
    int tok;
    bool declared;
    int seq;                    /* the order slice and Mutex types were first used: an inner one first */
};
static struct slice_type *slices;
static int nslices, nseq;

void slice_use(const struct type *t, int tok)
{
    const char *name = slice_name(t);
    bool writes = t->own == OWN_OWNED || t->own == OWN_BORROW_MUT;     /* (these two share a name and helpers) */
    /* at every use: at the first the elements' struct may not have its fields yet */
    if (type_owners(t))
        drop_use(t, tok);
    else if (writes && type_drops(t->base))
        drop_use(t->base, tok);
    for (int i = 0; i < nslices; i++)
        if (!strcmp(slices[i].name, name)) {
            if (tok < slices[i].tok && !slices[i].declared)
                slices[i].tok = tok;
            if (writes)
                slices[i].base = t->base;
            return;
        }
    slices = realloc(slices, (size_t)(nslices + 1) * sizeof *slices);
    struct slice_type *s = &slices[nslices++];
    s->name = name;
    s->elem = slice_elem_c(t);
    s->base = writes ? t->base : NULL;
    s->tok = tok;
    s->declared = false;
    s->seq = nseq++;
}

/* Mutex<T> types used: pc_mutex_T, its lock and unlock (PERSONALC.md 5.3) */
struct mutex_type {
    const char *name;
    const struct type *value;
    int tok, seq;
    bool declared;
};
static struct mutex_type *mutexes;
static int nmutexes;
static bool sync_used;

void sync_use(void)
{
    sync_used = true;
}

void mutex_use(const struct type *m, int tok)
{
    sync_used = true;
    for (int i = 0; i < nmutexes; i++)
        if (!strcmp(mutexes[i].name, m->spelling)) {
            if (tok < mutexes[i].tok && !mutexes[i].declared)
                mutexes[i].tok = tok;
            return;
        }
    mutexes = realloc(mutexes, (size_t)(nmutexes + 1) * sizeof *mutexes);
    mutexes[nmutexes++] = (struct mutex_type){ .name = m->spelling, .value = m->base, .tok = tok,
                                               .seq = nseq++ };
}

/* the functions spawn() starts: a wrapper each, pc_thread_F */
struct spawned { const char *fn; bool arg; int tok; bool declared; };
static struct spawned *spawns;
static int nspawns;

void spawn_use(const char *fn, bool arg, int tok)
{
    sync_used = true;
    for (int i = 0; i < nspawns; i++)
        if (!strcmp(spawns[i].fn, fn)) {
            if (tok < spawns[i].tok && !spawns[i].declared)
                spawns[i].tok = tok;
            return;
        }
    spawns = realloc(spawns, (size_t)(nspawns + 1) * sizeof *spawns);
    spawns[nspawns++] = (struct spawned){ .fn = fn, .arg = arg, .tok = tok };
}

/* structs with owned fields whose drop functions are used (and a Mutex
 * whose value owns something: its drop releases the value; and an owned slice
 * of owners: its drop releases each, then the slice) */
struct drop_type { const char *name, *c; const struct type *st; int tok; bool declared; };
static struct drop_type *drops;
static int ndrops;

void drop_use(const struct type *st, int tok)
{
    const char *name = drop_name(st);
    for (int i = 0; i < ndrops; i++)
        if (!strcmp(drops[i].name, name)) {
            if (tok < drops[i].tok && !drops[i].declared)
                drops[i].tok = tok;
            return;
        }
    struct type *u = type_unqual(st);
    u->tdname = NULL;
    drops = realloc(drops, (size_t)(ndrops + 1) * sizeof *drops);
    drops[ndrops].name = name;
    drops[ndrops].c = st->kind == TY_SLICE ? slice_name(st) : type_c(u, NULL);
    drops[ndrops].st = st;
    drops[ndrops].tok = tok;
    drops[ndrops++].declared = false;
}

/* what the releases of st's fields need (a Mutex's value, an array's or a slice's
 * elements): once all is parsed, for a field's struct may be known only then */
static void drop_needs(const struct type *st, int tok)
{
    bool one = st->kind == TY_MUTEX || st->kind == TY_ARRAY || st->kind == TY_SLICE;
    struct tagdef *d = one ? NULL : st->tag;
    int n = one ? 1 : d ? d->nfields : 0;
    for (int i = 0; i < n; i++) {
        struct type *f = d ? d->fields[i].type : st->base;
        if (f->kind == TY_PTR && f->own == OWN_SHARED)
            sync_use();                 /* pc_share_release */
        if (f->kind == TY_SLICE && f->own == OWN_OWNED)
            slice_use(f, tok);
        else if (f->kind == TY_PTR && (f->own == OWN_OWNED || f->own == OWN_SHARED) && type_drops(f->base))
            drop_use(f->base, tok);
        else if ((f->kind == TY_STRUCT || f->kind == TY_MUTEX) && type_drops(f))
            drop_use(f, tok);
        else if (f->kind == TY_ARRAY && type_owns(f))
            drop_use(f, tok);
    }
}

/* --- output -------------------------------------------------------------------------- */
static char *out;               /* the C, in memory */
static size_t out_len, out_cap;
static const char *out_file;
static int out_line;
static bool at_bol = true;
static char last_char = '\n';
static bool no_lines;           /* header mode: no #line */

static void out_n(const char *s, size_t n)
{
    if (out_len + n + 1 > out_cap) {
        while (out_len + n + 1 > out_cap)
            out_cap = out_cap ? out_cap * 2 : 65536;
        out = realloc(out, out_cap);
        if (!out)
            fatal("out of memory");
    }
    memcpy(out + out_len, s, n);
    out_len += n;
    out[out_len] = 0;
}

static void out_s(const char *s)
{
    out_n(s, strlen(s));
}

static void out_c(char c)
{
    out_n(&c, 1);
}

static bool word_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' ||
           c == '$';
}

static bool punct_char(char c)
{
    return c && strchr("+-<>=&|.#/*%^!:", c) != NULL;
}

static void put(const char *s, bool space)
{
    if (!*s)
        return;
    if (!at_bol && (space || (word_char(last_char) && word_char(s[0])) ||
                    (punct_char(last_char) && punct_char(s[0]))))
        out_c(' ');
    out_s(s);
    last_char = s[strlen(s) - 1];
    at_bol = false;
    if (strchr(s, '\n')) {
        out_file = NULL;    /* a #line again before the next token */
        at_bol = last_char == '\n';
    }
}

static void raw(const char *s)
{
    if (!at_bol) {
        out_c('\n');
        at_bol = true;
    }
    out_s(s);
    last_char = '\n';
    out_file = NULL;
}

static void sync_line(const struct tok *t)
{
    if (no_lines) {
        if (out_file && t->line > out_line && t->line <= out_line + 2) {
            while (out_line < t->line) {
                out_c('\n');
                out_line++;
            }
            at_bol = true;
        }
        out_file = t->file;
        out_line = t->line;
        return;
    }
    if (t->file != out_file || t->line < out_line || t->line > out_line + 8) {
        if (!at_bol)
            out_c('\n');
        out_s(fmt("#line %d \"", t->line));
        for (const char *p = t->file; *p; p++) {
            if (*p == '"' || *p == '\\')
                out_c('\\');
            out_c(*p);
        }
        out_s("\"\n");
        out_file = t->file;
        out_line = t->line;
        at_bol = true;
        last_char = '\n';
        return;
    }
    while (out_line < t->line) {
        out_c('\n');
        out_line++;
        at_bol = true;
        last_char = '\n';
    }
}

static void emit_range(int first, int last, bool top);

/* a copy of a range (a piece_range) shows only the edits of the nodes inside it */
static int copy_first = 0, copy_last = 1 << 30;

static bool mine(const struct piece *p)
{
    return p->of >= copy_first && p->ol <= copy_last;
}

static bool any_mine(const struct piece *p)
{
    for (; p; p = p->next)
        if (mine(p))
            return true;
    return false;
}

static void emit_pieces(struct piece *p)
{
    for (; p; p = p->next) {
        if (!mine(p))
            continue;
        if (p->text)
            put(p->text, true);
        else
            emit_range(p->first, p->last, false);
    }
}

static void directives(const char *d)
{
    if (!header_mode) {
        raw(d);
        return;
    }
    /* a .ph's #include "x.ph" is the generated x.h */
    const char *p = d;
    while (*p) {
        const char *e = strchr(p, '\n');
        size_t n = e ? (size_t)(e - p + 1) : strlen(p);
        char *line = xstrndup(p, n);
        char *ph = strstr(line, ".ph\"");
        if (ph && strstr(line, "include"))
            memmove(ph + 1, ph + 2, strlen(ph + 2) + 1);       /* ".ph\"" -> ".h\"" */
        raw(line);
        p += n;
    }
}

static void emit_range(int first, int last, bool top)
{
    int cf = copy_first, cl = copy_last;
    if (!top) {
        copy_first = first;
        copy_last = last;
    }
    for (int i = first; i <= last && i < ntoks;) {
        struct tok *t = &toks[i];
        struct edit *e = t->edit;
        if (top && t->directives)
            directives(t->directives);
        if (t->kind == T_EOF)
            break;
        struct skip *sk = e ? e->skips : NULL;
        while (sk && !any_mine(sk->p))
            sk = sk->next;
        if (sk && !sk->expanding) {
            /* the range's text replaced; the edits of nodes around it stay */
            int to = sk->to;
            struct edit *le = toks[to].edit;
            if (top)
                sync_line(t);
            for (struct piece *p = e->pre; p; p = p->next)
                if (!(p->of >= i && p->ol <= to)) {
                    struct piece one = *p;
                    one.next = NULL;
                    emit_pieces(&one);
                }
            sk->expanding = true;
            emit_pieces(sk->p);
            sk->expanding = false;
            for (struct piece *p = le ? le->post : NULL; p; p = p->next)
                if (!(p->of >= i && p->ol <= to)) {
                    struct piece one = *p;
                    one.next = NULL;
                    emit_pieces(&one);
                }
            i = to + 1;
            continue;
        }
        if (top)
            sync_line(t);
        if (e)
            emit_pieces(e->pre);
        if (e && e->has_repl && mine(e->repl))
            emit_pieces(e->repl);
        else
            put(t->text, t->space);
        if (e)
            emit_pieces(e->post);
        i++;
    }
    copy_first = cf;
    copy_last = cl;
}

static const char *prelude_size =
    "#ifndef PC_SIZE\n"
    "#define PC_SIZE\n"
    "typedef __SIZE_TYPE__ pc_size;\n"
    "#endif\n";

static const char *prelude =
    "#ifndef PC_PRELUDE\n"
    "#define PC_PRELUDE\n"
    "_Noreturn void pc_fail(const char *file, unsigned at, const char *what, pc_size a, pc_size b);\n"
    "_Noreturn void pc_oob(const char *file, unsigned at, pc_size i, pc_size n);\n"
    "_Noreturn void pc_stop(const char *file, unsigned at, const char *what);\n"
    "const char *pc_cstr(const char *p, pc_size n, const char *file, unsigned at);\n"
    "int pc_compare(const void *a, pc_size an, const void *b, pc_size bn);   /* compare() */\n"
    "/* find(): the index of the first element equal to v, or n */\n"
    "#define PC_FIND(p, n, v) ({ __typeof__(&*(p)) pc_fp_ = (p); pc_size pc_fn_ = (n), pc_fi_ = 0; \\\n"
    "    __typeof__(+*pc_fp_) pc_fv_ = (v); while (pc_fi_ < pc_fn_ && pc_fp_[pc_fi_] != pc_fv_) pc_fi_++; pc_fi_; })\n"
    "void *pc_alloc(pc_size size, pc_size n);\n"
    "void pc_free(void *p);\n"
    "void *memmove(void *to, const void *from, pc_size n);   /* libc's, for copy() */\n"
    "void *memset(void *to, int c, pc_size n);   /* libc's, for a local of variable length (zeroed) */\n"
    "static inline void pc_release_ptr(void *p)\n"
    "{\n"
    "    pc_free(*(void **)p);\n"
    "    *(void **)p = 0;\n"
    "}\n"
    "#define PC_TAKE(x) ({ __typeof__(x) pc_t_ = (x); (x) = (__typeof__(x)){0}; pc_t_; })\n"
    "#define PC_TAKE_AT(x) ({ __typeof__(x) *pc_q_ = &(x), pc_t_ = *pc_q_; *pc_q_ = (__typeof__(x)){0}; pc_t_; })\n"
    "/* the new value made, then the place's old value released, then the new stored */\n"
    "#define PC_SET(rel, x, ...) ({ __typeof__(x) pc_v_ = (__VA_ARGS__), *pc_p_ = &(x); rel(pc_p_); *pc_p_ = pc_v_; })\n"
    "/* an array's length (variadic: a compound literal has commas); of a pointer it would be\n"
    " * none, and it is pc_count_of_a_pointer(), a void value no number is made of: the compile\n"
    " * stops. Chosen while compiling, the array's is the same tokens as without the choice. */\n"
    "void pc_count_of_a_pointer(void);   /* never defined: never called */\n"
    "#define PC_COUNT(...) __builtin_choose_expr(__builtin_types_compatible_p(__typeof__(__VA_ARGS__), \\\n"
    "    __typeof__(&(__VA_ARGS__)[0])), pc_count_of_a_pointer(), sizeof(__VA_ARGS__) / sizeof((__VA_ARGS__)[0]))\n"
    "#define PC_ARR(T, ...) ((T){ (__VA_ARGS__), PC_COUNT(__VA_ARGS__) })\n"
    "#define PC_STR(T, s) ((T){ (s), sizeof(s) - 1 })\n"
    "/* %.*s's argument: the precision (at most INT_MAX), then the pointer: two arguments */\n"
    "#define PC_PS(p, n) (int)((n) < 0x7fffffff ? (n) : 0x7fffffff), (p)\n"
    "#define PC_CV(T, e) ({ __typeof__(e) pc_cv_ = (e); (T){ pc_cv_.ptr, pc_cv_.len }; })\n"
    "#define PC_SEQ_CST 5    /* __ATOMIC_SEQ_CST, which pecc does not define: Atomic<T>'s order */\n"
    "#endif\n";

/* the run time's thread types (rt/pcrt.h has the same, under the same
 * guard) and functions, for Mutex<T>, Condvar and Thread */
static const char *prelude_sync_types =
    "#ifndef PC_SYNC_TYPES\n"
    "#define PC_SYNC_TYPES\n"
    "typedef struct { unsigned int word; } pc_mutex;\n"
    "typedef struct { unsigned int seq, waiters; } pc_cond;\n"
    "typedef struct pc_thread pc_thread;\n"
    "#endif\n";

static const char *prelude_sync =
    "#ifndef PC_SYNC\n"
    "#define PC_SYNC\n"
    "void pc_mutex_lock(pc_mutex *m);\n"
    "void pc_mutex_unlock(pc_mutex *m);\n"
    "void pc_cond_wait(pc_cond *c, pc_mutex *m);\n"
    "void pc_cond_signal(pc_cond *c);\n"
    "void pc_cond_broadcast(pc_cond *c);\n"
    "pc_thread *pc_spawn(int (*fn)(void *), void *arg);\n"
    "int pc_join(pc_thread *t);\n"
    "static inline void pc_release_thread(pc_thread **t)    /* a Thread released: joined */\n"
    "{\n"
    "    if (*t)\n"
    "        pc_join(*t);\n"
    "    *t = 0;\n"
    "}\n"
    "void *pc_share(const void *obj, pc_size size);\n"
    "void pc_share_add(void *obj);\n"
    "int pc_share_release(void *obj);\n"
    "void pc_share_free(void *obj);\n"
    "static inline void pc_release_shared(void *p)    /* an owner of what owns nothing: the last frees it */\n"
    "{\n"
    "    void *s = *(void **)p;\n"
    "    if (s && pc_share_release(s))\n"
    "        pc_share_free(s);\n"
    "    *(void **)p = 0;\n"
    "}\n"
    "/* the lock of the Mutex M whose value the guard g points at (the value at its offset) */\n"
    "#define PC_LOCK_OF(M, g) (&((M *)(void *)((char *)(g) - __builtin_offsetof(M, value)))->lock)\n"
    "#endif\n";

static void slice_typedef(struct slice_type *s, bool protos)
{
    const char *n = s->name, *e = s->elem;
    raw(fmt("#ifndef %s_T\n#define %s_T\n"
            "typedef struct %s { %s *ptr; pc_size len; } %s;\n#endif\n", n, n, n, e, n));
    if (protos)
        raw(fmt("static inline %s *%s_at(%s s, pc_size i, const char *file, unsigned at);\n"
                "static inline %s %s_sub(%s s, pc_size from, pc_size n, const char *file, unsigned at);\n"
                "static inline %s %s_alloc(pc_size n);\n"
                "static inline void %s_release(%s *s);\n",
                e, n, n, n, n, n, n, n, n, n));
}

static void slice_helpers(struct slice_type *s)
{
    const char *n = s->name, *e = s->elem, *drop = "";
    for (int i = 0; i < ndrops && s->base && type_drops(s->base); i++)
        if (!strcmp(drops[i].name, drop_name(s->base)))
            drop = fmt("    for (pc_size i = 0; s->ptr && i < s->len; i++)\n"
                       "        %s(&s->ptr[i]);\n", drops[i].name);
    raw(fmt("#ifndef %s_F\n#define %s_F\n"
            "static inline %s *%s_at(%s s, pc_size i, const char *file, unsigned at)\n"
            "{\n"
            "    if (i >= s.len)\n"
            "        pc_fail(file, at, \"index out of range\", i, s.len);\n"
            "    return &s.ptr[i];\n"
            "}\n"
            "static inline %s %s_sub(%s s, pc_size from, pc_size n, const char *file, unsigned at)\n"
            "{\n"
            "    if (from > s.len || n > s.len - from)\n"
            "        pc_fail(file, at, \"subslice out of range\", from + n, s.len);\n"
            "    %s r = { s.ptr + from, n };\n"
            "    return r;\n"
            "}\n"
            "static inline %s %s_alloc(pc_size n)\n"
            "{\n"
            "    %s r = { (%s *)pc_alloc(sizeof(%s), n), n };\n"
            "    if (!r.ptr)\n"
            "        r.len = 0;\n"
            "    return r;\n"
            "}\n"
            "static inline void %s_release(%s *s)\n"
            "{\n"
            "%s"
            "    pc_free((void *)s->ptr);\n"
            "    s->ptr = 0;\n"
            "    s->len = 0;\n"
            "}\n"
            "#endif\n",
            n, n, e, n, n, n, n, n, n, n, n, n, e, e, n, n,
            drop));
}

/* a struct with owned fields: NAME(&value) releases its owned fields,
 * NAME_p(&pointer) that and the struct (an owned pointer's release), and
 * with threads NAME_s(&pointer) one owner of a shared one (its release: the
 * last owner drops and frees it, on whichever thread that is) */
static void drop_protos(struct drop_type *d)
{
    if (d->st->kind == TY_ARRAY) {
        raw(fmt("static inline void %s(void *p);\n", d->name));
        return;
    }
    if (d->st->kind == TY_SLICE) {
        raw(fmt("static inline void %s(%s *s);\n", d->name, d->c));
        return;
    }
    raw(fmt("static inline void %s(%s *s);\nstatic inline void %s_p(%s **p);\n",
            d->name, d->c, d->name, d->c));
    if (sync_used)
        raw(fmt("static inline void %s_s(const %s **p);\n", d->name, d->c));
}

/* an array of what owns something: NAME(&array) releases each element (a
 * local's cleanup, given the array's address: one function per element
 * type and length) */
static void array_drop_function(struct drop_type *d)
{
    const struct type *a = d->st;
    raw(fmt("#ifndef %s_F\n#define %s_F\n"
            "static inline void %s(void *p)\n"
            "{\n"
            "    %s = p;\n"
            "    for (pc_size i = 0; i < %ld; i++)\n"
            "        %s(&e[i]);\n"
            "}\n"
            "#endif\n",
            d->name, d->name, d->name, type_c(type_ptr(a->base), "e"), a->arrlen, release_name(a->base)));
}

/* an owned slice of owners, a type's own name beside the C type's release: C's
 * type is that of a slice of raw or borrowed ones too, which releases none */
static void slice_drop_function(struct drop_type *d)
{
    raw(fmt("#ifndef %s_F\n#define %s_F\n"
            "static inline void %s(%s *s)\n"
            "{\n"
            "    for (pc_size i = 0; s->ptr && i < s->len; i++)\n"
            "        %s(&s->ptr[i]);\n"
            "    %s_release(s);\n"
            "}\n"
            "#endif\n",
            d->name, d->name, d->name, d->c, release_name(d->st->base), d->c));
}

static void drop_function(struct drop_type *d)
{
    if (d->st->kind == TY_ARRAY) {
        array_drop_function(d);
        return;
    }
    if (d->st->kind == TY_SLICE) {
        slice_drop_function(d);
        return;
    }
    const char *body = "";
    struct tagdef *t = d->st->tag;
    if (d->st->kind == TY_MUTEX)
        body = fmt("    %s(&s->value);\n", release_name(d->st->base));
    for (int i = 0; t && i < t->nfields; i++) {
        struct field *f = &t->fields[i];
        if (f->name && type_owns(f->type))
            body = fmt("%s    %s(&s->%s);\n", body, release_name(f->type), f->name);
    }
    raw(fmt("#ifndef %s_F\n#define %s_F\n"
            "static inline void %s(%s *s)\n{\n%s}\n"
            "static inline void %s_p(%s **p)\n"
            "{\n"
            "    if (*p) {\n"
            "        %s(*p);\n"
            "        pc_free(*p);\n"
            "        *p = 0;\n"
            "    }\n"
            "}\n",
            d->name, d->name, d->name, d->c, body, d->name, d->c, d->name));
    if (sync_used)
        raw(fmt("static inline void %s_s(const %s **p)\n"
                "{\n"
                "    if (*p && pc_share_release((void *)*p)) {\n"
                "        %s((%s *)*p);\n"
                "        pc_share_free((void *)*p);\n"
                "    }\n"
                "    *p = 0;\n"
                "}\n",
                d->name, d->c, d->name, d->c));
    raw("#endif\n");
}

/* Mutex<T>: the value first, so an initializer's first element is the
 * value's (check.c lets none land in the lock); zeroed memory is an
 * unlocked Mutex. NAME_lock takes it and gives the value's address, the
 * guard; NAME_unlock (the guard's cleanup and unlock()) finds the lock from
 * the value (PC_LOCK_OF) and lets it go */
static void mutex_typedef(struct mutex_type *m, bool protos)
{
    const char *n = m->name;
    struct type *g = type_ptr((struct type *)m->value);
    raw(fmt("#ifndef %s_T\n#define %s_T\n"
            "typedef struct %s { %s; pc_mutex lock; } %s;\n#endif\n", n, n, n,
            type_c(m->value, "value"), n));
    if (protos)
        raw(fmt("static inline %s;\nstatic inline void %s_unlock(%s);\n",
                type_c(g, fmt("%s_lock(%s *m)", n, n)), n, type_c(type_ptr(g), "g")));
}

static void mutex_helpers(struct mutex_type *m)
{
    const char *n = m->name;
    struct type *g = type_ptr((struct type *)m->value);
    raw(fmt("#ifndef %s_F\n#define %s_F\n"
            "static inline %s\n"
            "{\n"
            "    pc_mutex_lock(&m->lock);\n"
            "    return &m->value;\n"
            "}\n"
            "static inline void %s_unlock(%s)\n"
            "{\n"
            "    if (*g) {\n"
            "        pc_mutex_unlock(PC_LOCK_OF(%s, *g));\n"
            "        *g = 0;\n"
            "    }\n"
            "}\n"
            "#endif\n",
            n, n, type_c(g, fmt("%s_lock(%s *m)", n, n)), n, type_c(type_ptr(g), "g"), n));
}

/* the typedefs of the slice and Mutex types first used in tokens first..last,
 * in the order they were first used (Slice<Mutex<T>> needs Mutex<T>'s) */
static void type_typedefs(int first, int last, bool protos)
{
    for (;;) {
        struct slice_type *s = NULL;
        struct mutex_type *m = NULL;
        for (int i = 0; i < nslices; i++)
            if (!slices[i].declared && slices[i].tok >= first && slices[i].tok <= last &&
                (!s || slices[i].seq < s->seq))
                s = &slices[i];
        for (int i = 0; i < nmutexes; i++)
            if (!mutexes[i].declared && mutexes[i].tok >= first && mutexes[i].tok <= last &&
                (!m || mutexes[i].seq < m->seq))
                m = &mutexes[i];
        if (m && (!s || m->seq < s->seq)) {
            mutex_typedef(m, protos);
            m->declared = true;
        } else if (s) {
            slice_typedef(s, protos);
            s->declared = true;
        } else {
            return;
        }
    }
}

static void spawn_proto(struct spawned *s)
{
    raw(fmt("static int pc_thread_%s(void *pc_a);\n", s->fn));
}

static void emit_items(bool protos)
{
    for (int u = 0; u < nunit; u++) {
        struct node *n = unit[u];
        /* its #-lines (a .ph's #include) before the typedefs that may need them */
        if (toks[n->first].directives) {
            directives(toks[n->first].directives);
            toks[n->first].directives = NULL;
        }
        type_typedefs(n->first, n->last, protos);
        for (int i = 0; protos && i < ndrops; i++)
            if (!drops[i].declared && drops[i].tok >= n->first && drops[i].tok <= n->last) {
                drop_protos(&drops[i]);
                drops[i].declared = true;
            }
        for (int i = 0; protos && i < nspawns; i++)
            if (!spawns[i].declared && spawns[i].tok >= n->first && spawns[i].tok <= n->last) {
                spawn_proto(&spawns[i]);
                spawns[i].declared = true;
            }
        int start = u == 0 ? 0 : n->first;
        int end = u + 1 < nunit ? unit[u + 1]->first - 1 : ntoks - 1;
        emit_range(start, end, true);
    }
    if (!nunit)
        emit_range(0, ntoks - 1, true);
}

/* the names of the files checks are in (where()) */
static void loc_file_names(void)
{
    for (int k = 0; k < nloc_files; k++) {
        const char *s = "\"";
        for (const char *p = loc_files[k]; *p; p++)
            s = fmt(*p == '"' || *p == '\\' ? "%s\\%c" : "%s%c", s, *p);
        raw(fmt("static const char pc_f%d[] __attribute__((unused)) = %s\";\n", k, s));
    }
}

/* the next unit's output from the start: nothing used, nothing written */
void emit_reset(void)
{
    edit_of = 0;
    edit_ol = 1 << 30;
    loc_files = NULL;
    nloc_files = 0;
    slices = NULL;
    nslices = nseq = 0;
    mutexes = NULL;
    nmutexes = 0;
    sync_used = false;
    spawns = NULL;
    nspawns = 0;
    drops = NULL;
    ndrops = 0;
    out = NULL;
    out_len = out_cap = 0;
    out_file = NULL;
    out_line = 0;
    at_bol = true;
    last_char = '\n';
    no_lines = false;
    copy_first = 0;
    copy_last = 1 << 30;
}

static void out_done(char **c, size_t *len)
{
    if (!at_bol)
        out_c('\n');
    if (!out)
        out_n("", 0);
    *c = out;
    *len = out_len;
    out = NULL;
    out_len = out_cap = 0;
}

void emit_unit(char **c, size_t *len)
{
    for (int i = 0; i < ndrops; i++)        /* (more come as it goes) */
        drop_needs(drops[i].st, drops[i].tok);
    raw("/* Personal C, translated by pecc */\n");
    raw(prelude_size);
    raw(prelude);
    if (sync_used) {
        raw(prelude_sync_types);
        raw(prelude_sync);
    }
    loc_file_names();
    emit_items(true);       /* (each type used is noted at a token of a unit: all are declared by now) */
    for (int i = 0; i < nslices; i++)
        slice_helpers(&slices[i]);
    for (int i = 0; i < nmutexes; i++)
        mutex_helpers(&mutexes[i]);
    for (int i = 0; i < ndrops; i++)
        drop_function(&drops[i]);
    /* each thread function behind the void * pc_spawn starts it with */
    for (int i = 0; i < nspawns; i++)
        raw(spawns[i].arg ? fmt("static int pc_thread_%s(void *pc_a)\n{\n    return %s(pc_a);\n}\n",
                                spawns[i].fn, spawns[i].fn)
                          : fmt("static int pc_thread_%s(void *pc_a)\n{\n    (void)pc_a;\n    return %s();\n}\n",
                                spawns[i].fn, spawns[i].fn));
    out_done(c, len);
}

void emit_header(char **c, size_t *len)
{
    no_lines = true;
    raw("/* Generated by pecc --header from a Personal C header:\n"
        " * slices are a pointer and a length, the ownership words left out. */\n");
    raw(prelude_size);
    if (sync_used)
        raw(prelude_sync_types);
    emit_items(false);
    out_done(c, len);
}
