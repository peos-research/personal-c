/* The parser (pc.h): C23 with GNU's extensions as the headers use them,
 * and Personal C's words in .pc and .ph lines. Identifiers are bound to
 * their symbols here (the scopes exist only while parsing), and the
 * edits that lower Personal C's declarations are made here (Slice<T>,
 * Option<T>, the ownership words, slice and owned parameters).
 *
 * Plain C is parsed only as far as its declarations: a function body from
 * a C header is skipped, and a declaration the parser cannot follow is
 * skipped to its `;` (it is copied out unchanged either way). */
#include "pc.h"

#include <errno.h>
#include <setjmp.h>
#include <stdlib.h>
#include <string.h>

struct node **unit;
int nunit;
bool header_mode;

static int pos;
static int unsafe_depth;
static int gt_split = -1;       /* `>>` closing two generics: its first half used */
static jmp_buf recover;
static bool recovering;         /* parsing plain C: errors skip the declaration */

/* --- scopes -------------------------------------------------------------------- */
struct tagent { const char *name; struct tagdef *def; };
struct scope {
    struct scope *up;
    struct sym **syms;
    int nsyms, cap;
    struct tagent *tags;
    int ntags, tcap;
};
static struct scope *scope;
static struct scope global_scope;
#define HSIZE 8192
static struct sym *ghash[HSIZE][4];     /* small open hash for the global scope */
static struct sym **gover;              /* overflow */
static int ngover;

static unsigned hash(const char *s)
{
    return (unsigned)(((size_t)s >> 3) * 2654435761u) % HSIZE;
}

static struct sym *lookup(const char *name)
{
    for (struct scope *s = scope; s && s != &global_scope; s = s->up)
        for (int i = s->nsyms - 1; i >= 0; i--)
            if (s->syms[i]->name == name)
                return s->syms[i];
    struct sym **b = ghash[hash(name)];
    for (int i = 0; i < 4; i++)
        if (b[i] && b[i]->name == name)
            return b[i];
    for (int i = ngover - 1; i >= 0; i--)
        if (gover[i]->name == name)
            return gover[i];
    return NULL;
}

static struct sym *lookup_here(const char *name)
{
    if (scope == &global_scope) {
        struct sym *s = lookup(name);
        return s && s->global ? s : NULL;
    }
    for (int i = scope->nsyms - 1; i >= 0; i--)
        if (scope->syms[i]->name == name)
            return scope->syms[i];
    return NULL;
}

static void declare(struct sym *s)
{
    if (scope == &global_scope) {
        s->global = true;
        struct sym **b = ghash[hash(s->name)];
        for (int i = 0; i < 4; i++)
            if (!b[i] || b[i]->name == s->name) {
                b[i] = s;
                return;
            }
        gover = realloc(gover, (size_t)(ngover + 1) * sizeof *gover);
        gover[ngover++] = s;
        return;
    }
    if (scope->nsyms == scope->cap) {
        scope->cap = scope->cap ? scope->cap * 2 : 16;
        scope->syms = realloc(scope->syms, (size_t)scope->cap * sizeof *scope->syms);
    }
    scope->syms[scope->nsyms++] = s;
}

static void push_scope(void)
{
    struct scope *s = xalloc(sizeof *s);
    s->up = scope;
    scope = s;
}

static void pop_scope(void)
{
    for (int i = 0; i < scope->nsyms; i++)
        if (!scope->syms[i]->scope_end)
            scope->syms[i]->scope_end = pos - 1;
    scope = scope->up;
}

static struct tagdef *tag_lookup(const char *name, bool here)
{
    for (struct scope *s = scope; s; s = s->up) {
        for (int i = s->ntags - 1; i >= 0; i--)
            if (s->tags[i].name == name)
                return s->tags[i].def;
        if (here)
            break;
    }
    return NULL;
}

static void tag_declare(struct tagdef *d)
{
    struct scope *s = scope;
    if (s->ntags == s->tcap) {
        s->tcap = s->tcap ? s->tcap * 2 : 16;
        s->tags = realloc(s->tags, (size_t)s->tcap * sizeof *s->tags);
    }
    s->tags[s->ntags].name = d->name;
    s->tags[s->ntags++].def = d;
}

/* --- tokens --------------------------------------------------------------------- */
static struct tok *tk(int i) { return &toks[i < ntoks ? i : ntoks - 1]; }
static struct tok *cur(void) { return tk(pos); }
static bool at(const char *p) { return is_p(cur(), p); }
static bool at_kw(const char *k) { return is_kw(cur(), k); }

/* a token as a message names it */
static const char *found(const struct tok *t)
{
    switch (t->kind) {
    case T_EOF: return "the end of the file";
    case T_STR: return "a string";
    case T_NUM: return fmt("the number %s", t->text);
    default: return fmt("'%s'", t->text);
    }
}

/* "expected X": what came instead is named, and underlined */
static _Noreturn void syntax(const char *f, const char *what)
{
    if (recovering)
        longjmp(recover, 1);
    const char *title = fmt(f, what);
    if (!strncmp(f, "expected", 8)) {
        error_at(cur(), "%s, found %s", title, found(cur()));
        diag_label("%s here", title);
    } else {
        error_at(cur(), "%s", title);
    }
    diag_fatal();
}

static bool accept(const char *p)
{
    if (at(p)) {
        pos++;
        return true;
    }
    return false;
}

static void expect(const char *p)
{
    if (!accept(p))
        syntax("expected '%s'", p);
}

static void expect_gt(void)
{
    if (gt_split == pos) {
        gt_split = -1;
        pos++;
    } else if (at(">>")) {
        gt_split = pos;
    } else {
        expect(">");
    }
}

static const char *ident(void)
{
    if (cur()->kind != T_IDENT)
        syntax("expected %s", "a name");
    return toks[pos++].text;
}

/* tokens up to the bracket that closes the one at pos */
static void skip_balanced(void)
{
    int depth = 0;
    do {
        if (cur()->kind == T_EOF)
            syntax("unbalanced %s", "brackets");
        if (at("(") || at("[") || at("{"))
            depth++;
        else if (at(")") || at("]") || at("}"))
            depth--;
        pos++;
    } while (depth > 0);
}

struct node *node_new(int kind, int first)
{
    struct node *n = xalloc(sizeof *n);
    n->kind = kind;
    n->first = first;
    n->last = first;
    n->pf = n->pl = first;
    n->pc = tk(first)->pc;
    n->in_unsafe = unsafe_depth > 0;
    return n;
}

void node_add(struct node *n, struct node *kid)
{
    n->list = realloc(n->list, (size_t)(n->nlist + 1) * sizeof *n->list);
    n->list[n->nlist++] = kid;
}

static struct node *done(struct node *n)
{
    n->last = pos - 1;
    n->pf = n->first;
    n->pl = n->last;
    return n;
}

/* --- attributes and other GNU words ---------------------------------------------- */
/* the attributes that change what the checks go by, or promise the compiler
 * what nothing makes sure of (noreturn is made sure of: flow.c) */
static const struct { const char *name, *why; } attrs_refused[] = {
    { "mode", "another type than the one written" },
    { "alias", "another function, of whatever type" },
    { "ifunc", "another function, of whatever type" },
    { "weakref", "another function, of whatever type" },
    { "weak", "where nothing defines it, its address is NULL" },
    { "naked", "a function without its entry and its return" },
    { "ms_abi", "a pointer to it would be called another way" },
    { "sysv_abi", "a pointer to it would be called another way" },
    { "transparent_union", "any of its members is passed as the others" },
    { "assume", "a check may be dropped by it, and nothing makes sure of it" },
    { "nonnull", "a check may be dropped by it, and nothing makes sure of it" },
    { "returns_nonnull", "a check may be dropped by it, and nothing makes sure of it" },
    { "const", "a call may be dropped by it, and nothing makes sure of it" },
    { "pure", "a call may be dropped by it, and nothing makes sure of it" },
    { "malloc", "nothing makes sure of it" },
};

/* token i is the attribute name (or __name__), not a word in another's arguments */
static bool is_attr(int i, const char *name)
{
    const char *w = tk(i)->text;
    return i > 0 && (!strcmp(w, name) || (!strncmp(w, "__", 2) && !strcmp(w, fmt("__%s__", name)))) &&
           tk(i - 1)->kind == T_PUNCT && tk(i + 1)->kind == T_PUNCT;
}

/* those among the tokens from..pos; cleanup calls a function nothing checks */
static void attr_check(int from)
{
    for (int i = from; i < pos && tk(from)->pc && !recovering; i++) {
        if (is_attr(i, "cleanup") && !unsafe_depth) {
            error_at(tk(i), "the cleanup attribute outside unsafe { }");
            diag_label("the function it calls is not checked");
            diag_help("an owned value is released where its scope ends; or call the function there");
        }
        for (size_t k = 0; k < (unsafe_depth ? 1 : sizeof attrs_refused / sizeof attrs_refused[0]); k++)
            if (is_attr(i, attrs_refused[k].name)) {
                error_at(tk(i), "the %s attribute", attrs_refused[k].name);
                diag_label("%s", attrs_refused[k].why);
                diag_help("%s", k ? "leave it out; or keep the function in C, and declare it `safe` in a .ph"
                                  : "write the type: int8_t, int64_t, ...");
            }
    }
}

static bool skip_attributes(void)
{
    bool any = false;
    for (;;) {
        int from = pos;
        if (at("__attribute__") || at("__attribute") || at("__declspec")) {
            pos++;
            skip_balanced();
            attr_check(from);
        } else if (at("[") && is_p(tk(pos + 1), "[")) {
            skip_balanced();
            attr_check(from);
        } else if (at("__extension__") || at("__restrict") || at("__restrict__") ||
                   at("_Nonnull") || at("_Nullable") || at("__unaligned")) {
            pos++;
        } else if (at("__asm__") || at("__asm") || at("asm")) {
            /* code at file level, a variable's register, another symbol's name */
            if (tk(from)->pc && !recovering && !unsafe_depth) {
                error_at(tk(from), "asm outside unsafe { }");
                diag_label("code, a register or a symbol nothing checks");
                diag_help("keep it in C, and declare the function `safe` in a .ph");
            }
            pos++;
            skip_balanced();
        } else {
            return any;
        }
        any = true;
    }
}

/* --- types and declarations --------------------------------------------------------- */
enum { ST_NONE, ST_TYPEDEF, ST_EXTERN, ST_STATIC, ST_AUTO, ST_REGISTER };

struct spec {
    struct type *type;
    int storage;
    bool is_thread_local, is_inline, constexpr_;
    int own;                    /* OWN_* from the ownership words */
    int own_tok, mut_tok;       /* -1: none */
    bool safe;
    int first, last;
    bool pcwords;               /* slice, optional or an ownership word */
};

struct declarator {
    struct type *type;
    int name_tok;               /* -1: abstract */
    int first, last;
    struct type *func;          /* the outermost function declarator's type, for a definition */
};

static struct type *parse_typename(void);
static struct node *parse_expr(void);
static struct node *parse_assign(void);
static struct node *parse_cond(void);
static struct node *parse_initializer(void);
static struct node *parse_block(void);
static struct node *parse_stmt(void);
static void parse_declarator(struct type *base, struct declarator *d, bool abstract, bool pc);
static bool parse_specifiers(struct spec *sp, bool in_struct);
static struct type *apply_own(struct type *t, int own, const struct tok *at_tok);
static void lower_spec(struct spec *sp, struct type *final);

static bool is_type_word(const struct tok *t)
{
    static const char *words[] = {
        "void", "char", "short", "int", "long", "float", "double", "signed", "__signed__",
        "__signed", "unsigned", "_Bool", "bool", "_Complex", "__complex__", "_Imaginary",
        "struct", "union", "enum", "typeof", "__typeof__", "__typeof", "typeof_unqual",
        "__typeof_unqual__", "_Atomic", "_Alignas", "alignas", "const", "__const",
        "volatile", "__volatile__", "__volatile", "restrict", "__restrict", "__restrict__",
        "typedef", "extern", "static", "auto", "register", "_Thread_local",
        "thread_local", "__thread", "inline", "__inline", "__inline__", "_Noreturn",
        "constexpr", "__int128", "_BitInt", "_Float16", "_Float32", "_Float64",
        "_Float128", "_Float32x", "_Float64x", "__float128", "_Decimal32", "_Decimal64",
        "_Decimal128", "__builtin_va_list", "__auto_type", "__extension__",
        "__attribute__", "__attribute", NULL
    };
    if (t->kind != T_IDENT)
        return false;
    for (int i = 0; words[i]; i++)
        if (strcmp(t->text, words[i]) == 0)
            return true;
    return false;
}

static bool is_typename_start(int i);

/* Personal C's type words are keywords where they can only be that, so C
 * that names a variable `owned` or `safe` keeps its names: the generic
 * ones before '<', the others before a type (PERSONALC.md 3, 4.8) */
static bool is_pc_word(int i, const char *kw)
{
    struct tok *t = tk(i);
    if (!is_kw(t, kw))
        return false;
    if (kw == K_Slice || kw == K_Option || kw == K_Mutex || kw == K_Atomic || kw == K_LockGuard)
        return is_p(tk(i + 1), "<");
    if (kw == K_borrow && is_kw(tk(i + 1), K_mut))
        return true;
    return is_typename_start(i + 1);
}

static bool is_pc_type_word(int i)
{
    return is_pc_word(i, K_owned) || is_pc_word(i, K_borrow) || is_pc_word(i, K_Slice) ||
           is_pc_word(i, K_Option) || is_pc_word(i, K_safe) || is_pc_word(i, K_shared) ||
           is_pc_word(i, K_weak) || is_pc_word(i, K_Mutex) || is_pc_word(i, K_Atomic) ||
           is_pc_word(i, K_LockGuard);
}

static bool is_typedef_name(int i)
{
    struct tok *t = tk(i);
    if (t->kind != T_IDENT)
        return false;
    struct sym *s = lookup(t->text);
    if (s)
        return s->kind == S_TYPEDEF;
    if (header_mode && !is_type_word(t)) {
        /* a .ph read as written: a name from a header it includes */
        struct tok *n = tk(i + 1);
        return n->kind == T_IDENT || is_p(n, "*") || is_p(n, ")") || is_p(n, ",") ||
               is_p(n, ">") || is_p(n, ">>") ||
               (is_p(n, "(") && is_p(tk(i + 2), "*"));   /* T (*name)(...) */
    }
    return false;
}

/* Condvar and Thread, plain names, are types where no declaration of the
 * name is in scope (as the built-in functions are, PERSONALC.md 3) */
static bool is_plain_pc_type(int i)
{
    struct tok *t = tk(i);
    return (is_kw(t, K_Condvar) || is_kw(t, K_Thread)) && !lookup(t->text);
}

static bool is_typename_start(int i)
{
    struct tok *t = tk(i);
    return is_type_word(t) || is_pc_type_word(i) || is_plain_pc_type(i) || is_typedef_name(i);
}

static struct type *arith(const char *spelling, int kind, bool is_unsigned)
{
    struct type *t = type_new(kind);
    t->spelling = intern(spelling, strlen(spelling));
    t->is_unsigned = is_unsigned;
    return t;
}

/* the tokens first..last as text (typeof, _BitInt, _Atomic(...)) */
static const char *tokens_text(int first, int last)
{
    const char *s = "";
    for (int i = first; i <= last; i++)
        s = fmt("%s%s%s", s, i > first ? " " : "", toks[i].text);
    return s;
}

/* the type of the place the tokens first..last name, a variable and its
 * fields and elements ([n], one token), or NULL: what typeof is of */
static const struct type *place_type(int first, int last)
{
    const struct sym *s = toks[first].kind == T_IDENT ? lookup(toks[first].text) : NULL;
    const struct type *t = s && s->kind == S_VAR ? s->type : NULL;
    for (int i = first + 1; t && i <= last;) {
        if (is_p(&toks[i], "[") && i + 2 <= last && is_p(&toks[i + 2], "]")) {
            t = t->base;
            i += 3;
        } else if ((is_p(&toks[i], ".") || is_p(&toks[i], "->")) && i < last) {
            const struct field *f = type_field(toks[i].text[0] == '-' ? t->base : t, toks[i + 1].text);
            t = f ? f->type : NULL;
            i += 2;
        } else {
            t = NULL;
        }
    }
    return t;
}

/* whether the tokens first..last compute an integer: numbers and places of
 * integer types, and the operators that give one of them */
static bool integer_tokens(int first, int last)
{
    static const char *ops[] = { "+", "-", "*", "/", "%", "&", "|", "^", "~", "<<", ">>", "(", ")", NULL };
    for (int i = first; i <= last; i++) {
        if (toks[i].kind == T_NUM) {
            char *end;
            strtoull(toks[i].text, &end, 0);
            if (end[strspn(end, "uUlL")])
                return false;           /* 1.5, 1e2 */
        } else if (toks[i].kind == T_IDENT) {
            int to = i;
            while (to < last && (is_p(&toks[to + 1], ".") || is_p(&toks[to + 1], "->") || is_p(&toks[to + 1], "[")))
                to += is_p(&toks[to + 1], "[") ? 3 : 2;
            const struct type *t = place_type(i, to < last ? to : last);
            if (!t || (t->kind != TY_INT && t->kind != TY_ENUM && t->kind != TY_BOOL && !t->integer))
                return false;
            i = to;
        } else {
            bool one = false;
            for (int k = 0; ops[k]; k++)
                one |= is_p(&toks[i], ops[k]);
            if (!one)
                return false;
        }
    }
    return true;
}

/* whether the tokens first..last are C's words of an integer type */
static bool integer_words(int first, int last)
{
    static const char *words[] = { "unsigned", "signed", "char", "short", "int", "long", "bool", "_Bool", NULL };
    for (int i = first; i <= last; i++) {
        bool one = false;
        for (int k = 0; words[k]; k++)
            one |= !strcmp(toks[i].text, words[k]);
        if (!one)
            return false;
    }
    return true;
}

long const_value(const struct node *e)
{
    if (!e)
        return -1;
    /* the checks trust it (an array's length, a bound): exact or -1 */
    const long max = 2147483647;    /* INT_MAX: C computes these in int; past it they wrap */
    if (e->kind == N_NUM) {
        const char *s = toks[e->first].text;
        int base = 10;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
            base = 16, s += 2;
        else if (s[0] == '0' && (s[1] == 'b' || s[1] == 'B'))
            base = 2, s += 2;
        else if (s[0] == '0')
            base = 8;
        char *end;
        errno = 0;
        long v = strtol(s, &end, base);
        if (end == s || errno || v < 0 || v > max)
            return -1;
        /* only an integer suffix may follow (4.5, 1e2 are not integers) */
        for (; *end; end++)
            if (!strchr("uUlL", *end))
                return -1;
        return v;
    }
    if (e->kind == N_BINARY && e->a && e->b) {
        long a = const_value(e->a), b = const_value(e->b), r = -1;
        if (a < 0 || b < 0)
            return -1;
        if (!strcmp(e->op, "*"))
            r = b && a > max / b ? -1 : a * b;
        else if (!strcmp(e->op, "+"))
            r = a + b;
        else if (!strcmp(e->op, "-"))
            r = a - b;
        else if (!strcmp(e->op, "/") && b)
            r = a / b;
        else if (!strcmp(e->op, "<<") && b < 31 && a <= max >> b)
            r = a << b;
        return r >= 0 && r <= max ? r : -1;
    }
    return -1;
}

/* an Atomic, a Mutex or a Condvar is changed wherever it is (through a
 * read-only borrow too), so what holds one is never const: C may put a
 * const object in read-only memory */
static void const_atomic(const struct type *t, int name_tok)
{
    const struct type *v = t;
    while (v->kind == TY_ARRAY && !v->is_const)
        v = v->base;
    const char *what = type_sync_held(t);
    if (!v->is_const || !what)
        return;
    error_at(tk(name_tok), "'%s' is const and holds %s", tk(name_tok)->text, what);
    diag_label("%s", type_pc(t));
    diag_help("leave out const: %s, and C may put a const object in read-only memory",
              what[3] == 'a' ? "an atomic changes through store, fetch_add and the others" :
              what[2] == 'M' ? "a Mutex changes when it is locked" :
                               "a Condvar changes when it is waited on and signalled");
}

/* where a LockGuard, a Thread, a Mutex and a Condvar may be (PERSONALC.md
 * 5.2, 5.3, 5.5): a guard only as a local variable, a Thread only behind an
 * owned pointer, a Mutex and a Condvar not as a parameter or a return
 * value, a global Mutex only of a value that owns nothing */
enum { AT_LOCAL, AT_GLOBAL, AT_FIELD, AT_PARAM, AT_RETURN, AT_TYPEDEF };

static void sync_rules(const struct type *t, int name_tok, int at)
{
    struct tok *nt = tk(name_tok);
    /* a Thread is held by an owned pointer that is t or an element of t's
     * slices and arrays (owner: the type just passed is one) */
    bool outer = true, owner = false;
    for (const struct type *in = t; in;
         in = in->kind == TY_PTR || in->kind == TY_ARRAY || in->kind == TY_SLICE ? in->base : NULL) {
        bool thread_ok = owner;
        owner = in->kind == TY_PTR && in->own == OWN_OWNED && outer;
        outer = outer && (in->kind == TY_ARRAY || in->kind == TY_SLICE);
        if (in->guard && (in != t || (at != AT_LOCAL && at != AT_TYPEDEF))) {
            static const char *title[] = {
                [AT_LOCAL] = "a LockGuard is kept only in a local variable of its own",
                [AT_GLOBAL] = "a LockGuard is not kept in a global or static",
                [AT_FIELD] = "a LockGuard is not stored in a struct",
                [AT_PARAM] = "a LockGuard is not passed",
                [AT_RETURN] = "a LockGuard is not returned",
                [AT_TYPEDEF] = "a LockGuard is kept only in a local variable of its own",
            };
            error_at(nt, "%s", in != t ? title[AT_LOCAL] : title[at]);
            diag_label("'%s' is %s", nt->text, type_pc(t));
            if (at == AT_PARAM && in == t)
                diag_help("lend what it guards: a parameter borrow mut %s * takes the guard as it is",
                          type_pc(in->base));
            else if (at == AT_RETURN && in == t)
                diag_help("return the value (a copy of it), or lock in the caller");
            else
                diag_help("keep it in a local variable, LockGuard<T> g = lock(m): the lock is held "
                          "until its scope ends");
            return;
        }
        if (in->kind == TY_THREAD && !thread_ok) {
            error_at(nt, "a Thread is held through owned Thread *");
            diag_label("'%s' is %s", nt->text, type_pc(t));
            diag_help("write owned Option<Thread *> for what spawn() gives, or owned Thread * once it "
                      "is compared with NULL; several are an owned Slice<owned Option<Thread *>> or an array "
                      "owned Option<Thread *> t[N]");
            return;
        }
    }
    if ((at == AT_PARAM || at == AT_RETURN) && (t->kind == TY_MUTEX || t->kind == TY_COND)) {
        if (at == AT_PARAM) {
            error_at(nt, "a %s is not passed by value", t->kind == TY_MUTEX ? "Mutex<...>" : "Condvar");
            diag_label("%s", type_pc(t));
            diag_help("lend it (borrow %s *), or lend the struct that holds it", type_pc(t));
        } else {
            error_at(nt, "'%s' returns a %s", nt->text, t->kind == TY_MUTEX ? "Mutex<...>" : "Condvar");
            diag_label("not returned by value: its lock would be copied with it");
            diag_help("return an owned pointer to it, or the struct that holds it");
        }
        return;
    }
    const struct type *m = t;
    while (m->kind == TY_ARRAY)
        m = m->base;
    if (at == AT_GLOBAL && m->kind == TY_MUTEX && type_drops(m)) {
        error_at(nt, "a global or static %s is not supported", type_pc(m));
        diag_label("'%s' holds owned values that would never be released", nt->text);
        diag_help("keep it in a local variable or a struct, and lend it on");
    }
}

/* The arrays' lengths of the local declaration being read that are not
 * constant: check.c checks them, as any expression, and that they are
 * lengths. In a parameter, a type name or a struct (plain_lens) a length is
 * looked at by nobody after this: only what cannot do harm. */
static struct node *lens;
static int plain_lens;

static bool plain_length(const struct node *e)
{
    if (!e || const_expr(e))
        return true;
    if (e->kind == N_UNARY && (!strcmp(e->op, "&") || !strcmp(e->op, "*")))
        return false;
    return e->kind == N_IDENT || ((e->kind == N_UNARY || e->kind == N_CAST || e->kind == N_BINARY || e->kind == N_COND) &&
                                  plain_length(e->a) && plain_length(e->b) && plain_length(e->c));
}

static void array_length(struct node *e)
{
    if (const_expr(e) || !e->pc || recovering)
        return;
    if (!plain_lens) {
        struct node *l = lens ? node_new(N_COMMA, lens->first) : e;
        if (lens) {
            l->a = lens;
            l->b = e;
            l->last = l->pl = e->last;
        }
        lens = l;
    } else if (!plain_length(e) && !unsafe_depth) {
        error_node(e, "the length of an array computed here");
        diag_label("only names, numbers and arithmetic are checked in it");
        diag_help("compute it before, in a variable, and name that");
    }
}

static void parse_struct_body(struct tagdef *d)
{
    plain_lens++;
    expect("{");
    while (!at("}")) {
        if (cur()->kind == T_EOF)
            syntax("expected '%s'", "}");
        if (accept(";"))
            continue;
        if (at("_Static_assert") || at("static_assert")) {
            pos++;
            skip_balanced();
            expect(";");
            continue;
        }
        struct spec sp;
        int first = pos;
        parse_specifiers(&sp, true);
        if (accept(";")) {
            /* an anonymous struct or union member: its fields are the parent's */
            if ((sp.type->kind == TY_STRUCT || sp.type->kind == TY_UNION) && sp.type->tag) {
                struct tagdef *in = sp.type->tag;
                d->flat = true;
                for (int i = 0; i < in->nfields; i++) {
                    d->fields = realloc(d->fields, (size_t)(d->nfields + 1) * sizeof *d->fields);
                    d->fields[d->nfields] = in->fields[i];
                    d->fields[d->nfields++].in_union |= sp.type->kind == TY_UNION;
                }
            }
            continue;
        }
        for (;;) {
            struct declarator dc;
            if (at(":")) {
                dc.type = sp.type;
                dc.name_tok = -1;
            } else {
                parse_declarator(sp.type, &dc, false, tk(first)->pc);
            }
            if (at(":") && dc.type->atomic && tk(first)->pc && !recovering) {
                error_at(cur(), "an Atomic<...> is not a bit-field");
                diag_label("its bits are not a value of their own in memory");
                diag_help("leave out ': N'");
            }
            if (accept(":"))
                parse_cond();
            skip_attributes();
            dc.type = apply_own(dc.type, sp.own, sp.own_tok >= 0 ? tk(sp.own_tok) : tk(first));
            if (tk(first)->pc && !recovering) {
                const_atomic(dc.type, dc.name_tok >= 0 ? dc.name_tok : first);
                sync_rules(dc.type, dc.name_tok >= 0 ? dc.name_tok : first, AT_FIELD);
            }
            if (tk(first)->pc && sp.pcwords)
                lower_spec(&sp, dc.type);
            if (tk(first)->pc && !recovering) {
                struct type *ft = dc.type;
                int nt = dc.name_tok >= 0 ? dc.name_tok : first;
                if ((ft->kind == TY_PTR || ft->kind == TY_SLICE) &&
                    (ft->own == OWN_OWNED || ft->kind == TY_SLICE || ft->own != OWN_NONE)) {
                    if ((ft->own == OWN_OWNED || ft->own == OWN_SHARED) && !ft->optional) {
                        struct type *o = type_copy(ft);
                        o->optional = true;
                        error_at(tk(nt), "%s field must be an Option",
                                 ft->own == OWN_OWNED ? "an owned" : "a shared");
                        diag_label("'%s' is %s", tk(nt)->text, type_pc(ft));
                        diag_help("write %s: a new struct (from alloc() or { 0 }) starts with "
                                  "it NULL, so zeroed memory is always a valid struct", type_pc(o));
                    }
                    /* a borrow field makes a borrowing struct (4.3): its values
                     * are checked where they are made, kept and returned */
                } else if (ft->kind == TY_ARRAY && type_owns(ft->base)) {
                    error_at(tk(nt), "an array of %s in a struct is not supported yet",
                             type_pc(ft->base));
                    diag_label("'%s'", tk(nt)->text);
                    diag_help("an owned Option<Slice<...>> field of them is");
                }
                if (d->kind == TY_UNION && type_owns(ft)) {
                    error_at(tk(nt), "a union's member that owns: %s", type_pc(ft));
                    diag_label("which member holds a value is not known, so nothing could release it");
                    diag_help("use a struct with a tag, or keep a raw pointer in unsafe { }");
                }
            }
            if (dc.name_tok >= 0) {
                d->fields = realloc(d->fields, (size_t)(d->nfields + 1) * sizeof *d->fields);
                d->fields[d->nfields++] = (struct field){ .name = toks[dc.name_tok].text, .type = dc.type };
            }
            if (!accept(","))
                break;
        }
        expect(";");
    }
    expect("}");
    plain_lens--;
    d->complete = true;
}

static int in_angles;      /* reading the type inside Slice<...>, Atomic<...>, ... */

/* The type inside < >. The C it becomes only names it, so it is defined before. */
static struct type *parse_inside(void)
{
    in_angles++;
    struct type *t = parse_typename();
    in_angles--;
    return t;
}

static struct type *parse_tagged(void)
{
    int word = pos;
    int kind = at("struct") ? TY_STRUCT : at("union") ? TY_UNION : TY_ENUM;
    pos++;
    skip_attributes();
    const char *name = NULL;
    if (cur()->kind == T_IDENT && !at("{"))
        name = ident();
    skip_attributes();
    struct tagdef *d = NULL;
    bool body = at("{") || (kind == TY_ENUM && at(":"));
    if (name)
        d = tag_lookup(name, body || at(";"));
    int angles = in_angles;
    if (body && angles) {
        error_at(tk(word), "a type is defined inside < >");
        diag_label("this %s", tk(word)->text);
        diag_help("define it before and give its name inside the brackets");
    }
    in_angles = 0;
    if (!d || (body && d->complete)) {
        d = xalloc(sizeof *d);
        d->name = name;
        d->kind = kind;
        if (name)
            tag_declare(d);
    }
    struct type *t = type_new(kind);
    t->tag = d;
    if (kind == TY_ENUM) {
        t->spelling = "int";
        if (accept(":"))
            parse_typename();
        if (at("{")) {
            pos++;
            while (!at("}")) {
                int nt = pos;
                const char *en = ident();
                skip_attributes();
                if (accept("="))
                    parse_cond();
                struct sym *s = xalloc(sizeof *s);
                s->kind = S_ENUMC;
                s->name = en;
                s->type = arith("int", TY_INT, false);
                s->tok = nt;
                s->pc = tk(nt)->pc;
                s->id = -1;
                declare(s);
                if (!accept(","))
                    break;
            }
            expect("}");
            d->complete = true;
        }
    } else if (at("{")) {
        parse_struct_body(d);
    }
    in_angles = angles;
    skip_attributes();
    return t;
}

/* Declaration specifiers. Returns false if there were none. */
static bool parse_specifiers(struct spec *sp, bool in_struct)
{
    (void)in_struct;
    memset(sp, 0, sizeof *sp);
    sp->own_tok = sp->mut_tok = -1;
    sp->first = pos;
    int nchar = 0, nshort = 0, nint = 0, nlong = 0, nsigned = 0, nunsigned = 0;
    int nfloat = 0, ndouble = 0, ncomplex = 0, nvoid = 0, nbool = 0, nint128 = 0, nauto = 0;
    const char *other = NULL;   /* _FloatN, _BitInt(N), ... spelled as written */
    struct type *t = NULL;
    bool is_const = false, is_volatile = false, any = false;

    for (;;) {
        struct tok *c = cur();
        if (skip_attributes()) {
            any = true;
            continue;
        }
        if (is_pc_word(pos, K_owned) || is_pc_word(pos, K_borrow) || is_pc_word(pos, K_shared)) {
            if (sp->own_tok >= 0) {
                error_at(c, "one ownership word per declaration");
                diag_label("a second one");
                note_at(tk(sp->own_tok), "the first");
                diag_help("keep one of owned, shared, borrow and borrow mut");
            }
            sp->own = is_kw(c, K_owned) ? OWN_OWNED : is_kw(c, K_shared) ? OWN_SHARED : OWN_BORROW;
            if (sp->own == OWN_SHARED)
                sync_use();             /* its release and share() are the run time's */
            sp->own_tok = pos++;
            if (sp->own == OWN_BORROW && at_kw(K_mut)) {
                sp->own = OWN_BORROW_MUT;
                sp->mut_tok = pos++;
            }
            sp->pcwords = any = true;
            continue;
        }
        if (is_pc_word(pos, K_safe)) {
            sp->safe = true;
            edit_replace(pos++, "");
            any = true;
            continue;
        }
        if (is_pc_word(pos, K_weak)) {
            error_at(c, "'%s' is not supported yet", c->text);
            diag_label("pecc does not handle it yet");
            pos++;
            any = true;
            continue;
        }
        if (is_pc_word(pos, K_Mutex) || is_pc_word(pos, K_LockGuard)) {
            /* Mutex<T>: pc_mutex_T, a lock and the value; LockGuard<T>: a
             * borrow mut T * that lets go of the lock (check.c) */
            bool mutex = is_kw(c, K_Mutex);
            if (t || nint || nlong || nchar || nshort || nunsigned || nsigned || nbool) {
                error_at(c, "a type and %s<> together", c->text);
                diag_label("a type is named before it");
                diag_help("the type goes inside the brackets: %s<int>, not int %s<...>", c->text, c->text);
                diag_fatal();
            }
            int first = pos++;
            expect("<");
            struct type *in = parse_inside();
            expect_gt();
            int last = gt_split >= 0 ? gt_split : pos - 1;
            if (in->kind == TY_VOID || in->kind == TY_FUNC || in->kind == TY_ARRAY ||
                in->kind == TY_THREAD) {
                error_at(c, "%s<%s>: the value is not one a lock can hold", c->text, type_pc(in));
                diag_label("a value: not void, a function, an array or a Thread");
                if (in->kind == TY_ARRAY)
                    diag_help("put the array in a struct: %s<struct ...>", c->text);
            } else if (in->atomic || in->guard || in->kind == TY_MUTEX || in->kind == TY_COND) {
                error_at(c, "%s<%s>: the value of a Mutex is plain data", c->text, type_pc(in));
                diag_label("%s inside the brackets", in->guard ? "a LockGuard" : "what synchronizes itself");
                diag_help("keep it beside the Mutex, as a field of the same struct");
            } else if (type_is_borrow(in)) {
                error_at(c, "%s<%s>: a borrow is not kept in a Mutex", c->text, type_pc(in));
                diag_label("it would outlive what it borrows");
                diag_help("keep an owned value in the Mutex (owned Option<...>)");
            } else if (in->is_const || in->is_volatile) {
                error_at(c, "%s<%s>: the type inside is plain", c->text, type_pc(in));
                diag_label("a qualifier inside the brackets");
                diag_help("the value changes through the lock: write %s<%s>", c->text,
                          type_c(type_unqual(in), NULL));
            }
            if (mutex) {
                t = type_new(TY_MUTEX);
                t->base = type_unqual(in);
                t->spelling = mutex_name(in);
                mutex_use(t, first);
            } else {
                t = type_ptr(type_unqual(in));
                t->own = OWN_BORROW_MUT;
                t->guard = true;
            }
            sp->pcwords = any = true;
            sp->last = last;
            tok_edit(first)->span = t;
            tok_edit(first)->span_to = last;
            continue;
        }
        if (is_plain_pc_type(pos) && !t && !nint && !nlong && !nchar && !nshort && !nunsigned &&
            !nsigned && !nbool && !nvoid && !nfloat && !ndouble && !other && !nint128) {
            bool cv = is_kw(c, K_Condvar);
            t = type_new(cv ? TY_COND : TY_THREAD);
            t->spelling = cv ? "pc_cond" : "pc_thread";
            edit_replace(pos++, t->spelling);
            sync_use();
            any = true;
            continue;
        }
        if (is_pc_word(pos, K_Atomic)) {
            /* Atomic<T>: plain T in C, used only through the built-ins (check.c) */
            if (t || nint || nlong || nchar || nshort || nunsigned || nsigned || nbool) {
                error_at(c, "a type and Atomic<> together");
                diag_label("a type is named before it");
                diag_help("the type goes inside the brackets: Atomic<int>, not int Atomic<...>");
                diag_fatal();
            }
            int first = pos++;
            expect("<");
            struct type *in = parse_inside();
            expect_gt();
            int last = gt_split >= 0 ? gt_split : pos - 1;
            bool narrow = in->kind == TY_INT && in->spelling && !strstr(in->spelling, "128") &&
                          !strstr(in->spelling, "_BitInt");
            if (!narrow && in->kind != TY_BOOL && in->kind != TY_ENUM) {
                error_at(c, "Atomic<%s>: an atomic holds an integer, bool or an enum", type_pc(in));
                diag_label("an integer type of up to 64 bits, bool or an enum");
                if (in->kind == TY_PTR || in->kind == TY_SLICE)
                    diag_help("keep the pointer in a Mutex<...>, or the index of what it points at in "
                              "an Atomic<size_t>");
                else if (in->kind == TY_STRUCT || in->kind == TY_UNION)
                    diag_help("make its fields atomic one by one, or keep it in a Mutex<%s>", type_pc(in));
            } else if (in->is_const || in->is_volatile || in->atomic) {
                error_at(c, "Atomic<%s>: the type inside is plain", type_pc(in));
                diag_label("%s", in->atomic ? "an atomic of an atomic" : "a qualifier inside the brackets");
                diag_help("an atomic's value changes, through the built-ins only: write Atomic<%s>",
                          type_c(type_unqual(in), NULL));
            }
            t = type_unqual(in);
            t->atomic = true;
            sp->pcwords = any = true;
            sp->last = last;
            tok_edit(first)->span = t;
            tok_edit(first)->span_to = last;
            continue;
        }
        if (is_pc_word(pos, K_Slice) || is_pc_word(pos, K_Option)) {
            if (t || nint || nlong || nchar) {
                error_at(c, "a type and %s<> together", c->text);
                diag_label("a type is named before it");
                diag_help("the type goes inside the brackets: %s<int>, not int %s<...>", c->text, c->text);
                diag_fatal();
            }
            bool is_slice = is_kw(c, K_Slice);
            int first = pos++;
            expect("<");
            if (!is_slice && (is_pc_word(pos, K_owned) || is_pc_word(pos, K_borrow) ||
                              is_pc_word(pos, K_shared))) {
                error_at(cur(), "the ownership word goes in front of Option<...>");
                diag_label("inside Option<...>");
                diag_help("write %s%s Option<...>, as const goes in front", cur()->text,
                          is_kw(tk(pos + 1), K_mut) ? " mut" : "");
            }
            struct type *in = parse_inside();
            expect_gt();
            int last = pos - 1;
            if (gt_split >= 0)
                last = gt_split;
            if (is_slice) {
                if (in->kind == TY_VOID || in->kind == TY_FUNC || in->kind == TY_ARRAY) {
                    error_at(c, "Slice<%s> is not a slice of values", type_pc(in));
                    diag_label("a slice holds values: not void, a function or an array");
                } else if ((in->kind == TY_PTR || in->kind == TY_SLICE) &&
                           (in->own == OWN_OWNED || in->own == OWN_SHARED) && !in->optional) {
                    struct type *o = type_copy(in);
                    o->optional = true;
                    error_at(c, "Slice<%s>: an element that owns is an Option", type_pc(in));
                    diag_label("alloc_slice() makes the elements NULL");
                    diag_help("write Slice<%s>, as an owned field is", type_pc(o));
                }
                t = type_new(TY_SLICE);
                t->base = in;
                t->own = OWN_BORROW;
            } else {
                if (in->guard) {
                    error_at(c, "Option<%s>: %s is never NULL", type_pc(in), type_pc(in));
                    diag_label("lock() waits for the lock: it always gives a guard");
                    diag_help("leave out Option<>");
                } else if (in->kind != TY_PTR && in->kind != TY_SLICE) {
                    error_at(c, "Option<%s>: %s is never NULL", type_pc(in), type_pc(in));
                    diag_label("only a pointer or a slice may be NULL");
                    diag_help("leave out Option<>, or make it Option<%s *>", type_pc(in));
                }
                t = type_copy(in);
                t->optional = true;
            }
            /* lowered by lower_spec once the declarator says what it declares */
            sp->pcwords = any = true;
            sp->last = last;
            tok_edit(first)->span = t;
            tok_edit(first)->span_to = last;
            continue;
        }
        if (c->kind != T_IDENT)
            break;
        const char *w = c->text;
        if (!strcmp(w, "typedef")) sp->storage = ST_TYPEDEF;
        else if (!strcmp(w, "extern")) sp->storage = ST_EXTERN;
        else if (!strcmp(w, "static")) sp->storage = ST_STATIC;
        else if (!strcmp(w, "auto")) sp->storage = ST_AUTO, nauto++;
        else if (!strcmp(w, "register")) sp->storage = ST_REGISTER;
        else if (!strcmp(w, "_Thread_local") || !strcmp(w, "thread_local") || !strcmp(w, "__thread"))
            sp->is_thread_local = true;
        else if (!strcmp(w, "inline") || !strcmp(w, "__inline") || !strcmp(w, "__inline__") ||
                 !strcmp(w, "_Noreturn"))
            sp->is_inline = true;
        else if (!strcmp(w, "constexpr")) sp->constexpr_ = true;
        else if (!strcmp(w, "const") || !strcmp(w, "__const")) is_const = true;
        else if (!strcmp(w, "volatile") || !strcmp(w, "__volatile__") || !strcmp(w, "__volatile"))
            is_volatile = true;
        else if (!strcmp(w, "restrict")) ;
        else if (!strcmp(w, "void")) nvoid++;
        else if (!strcmp(w, "char")) nchar++;
        else if (!strcmp(w, "short")) nshort++;
        else if (!strcmp(w, "int")) nint++;
        else if (!strcmp(w, "long")) nlong++;
        else if (!strcmp(w, "float")) nfloat++;
        else if (!strcmp(w, "double")) ndouble++;
        else if (!strcmp(w, "signed") || !strcmp(w, "__signed__") || !strcmp(w, "__signed")) nsigned++;
        else if (!strcmp(w, "unsigned")) nunsigned++;
        else if (!strcmp(w, "_Bool") || !strcmp(w, "bool")) nbool++;
        else if (!strcmp(w, "_Complex") || !strcmp(w, "__complex__") || !strcmp(w, "_Imaginary")) ncomplex++;
        else if (!strcmp(w, "__int128")) nint128++;
        else if (!strcmp(w, "_Float16") || !strcmp(w, "_Float32") || !strcmp(w, "_Float64") ||
                 !strcmp(w, "_Float128") || !strcmp(w, "_Float32x") || !strcmp(w, "_Float64x") ||
                 !strcmp(w, "__float128") || !strcmp(w, "_Decimal32") || !strcmp(w, "_Decimal64") ||
                 !strcmp(w, "_Decimal128"))
            other = w;
        else if (!strcmp(w, "__builtin_va_list") || !strcmp(w, "__auto_type")) {
            t = type_new(TY_UNKNOWN);
            t->spelling = w;
        } else if (!strcmp(w, "_BitInt") || !strcmp(w, "_Alignas") || !strcmp(w, "alignas")) {
            int s = pos++;
            skip_balanced();
            if (w[1] == 'B')
                other = tokens_text(s, pos - 1);
            any = true;
            continue;
        } else if (!strcmp(w, "_Atomic") && is_p(tk(pos + 1), "(")) {
            int s = pos++;
            skip_balanced();
            t = type_new(TY_UNKNOWN);
            t->spelling = tokens_text(s, pos - 1);
            t->integer = integer_words(s + 2, pos - 2);
            any = true;
            continue;
        } else if (!strcmp(w, "_Atomic")) ;
        else if (!strcmp(w, "typeof") || !strcmp(w, "__typeof__") || !strcmp(w, "__typeof") ||
                 !strcmp(w, "typeof_unqual") || !strcmp(w, "__typeof_unqual__")) {
            int s = pos++;
            if (at("(") && is_typename_start(pos + 1)) {
                pos++;
                t = parse_typename();
                expect(")");
            } else {
                skip_balanced();
                const struct type *of = place_type(s + 2, pos - 2);
                t = type_new(TY_UNKNOWN);
                t->spelling = tokens_text(s, pos - 1);
                if (of && of->kind == TY_FLOAT)
                    t = type_unqual(of);        /* (a double's conversions are followed: 4.9) */
                else
                    t->integer = integer_tokens(s + 2, pos - 2);
            }
            any = true;
            continue;
        } else if (!strcmp(w, "struct") || !strcmp(w, "union") || !strcmp(w, "enum")) {
            t = parse_tagged();
            any = true;
            continue;
        } else if (!t && !nchar && !nshort && !nint && !nlong && !nsigned && !nunsigned &&
                   !nfloat && !ndouble && !nvoid && !nbool && !other && !nint128 &&
                   is_typedef_name(pos)) {
            struct sym *s = lookup(w);
            if (s && s->kind == S_TYPEDEF) {
                t = type_copy(s->type);
            } else {
                t = type_new(TY_UNKNOWN);
                t->spelling = w;
            }
            t->tdname = w;
        } else
            break;
        pos++;
        any = true;
    }
    if (!sp->last || sp->last < pos - 1)
        sp->last = pos - 1;
    if (!any)
        return false;

    if (!t) {
        const char *u = nunsigned ? "unsigned " : nsigned && nchar ? "signed " : "";
        if (nvoid)
            t = arith("void", TY_VOID, false);
        else if (nbool)
            t = arith("_Bool", TY_BOOL, true);
        else if (other)
            t = arith(fmt("%s%s", nunsigned ? "unsigned " : "", other),
                      other[1] == 'B' ? TY_INT : TY_FLOAT, nunsigned > 0);
        else if (nfloat || ndouble)
            t = arith(fmt("%s%s%s", nlong ? "long " : "", nfloat ? "float" : "double",
                          ncomplex ? " _Complex" : ""), TY_FLOAT, false);
        else if (nint128)
            t = arith(fmt("%s__int128", u), TY_INT, nunsigned > 0);
        else if (nchar)
            t = arith(fmt("%schar", u), TY_INT, nunsigned > 0);
        else if (nshort)
            t = arith(fmt("%sshort", u), TY_INT, nunsigned > 0);
        else if (nlong >= 2)
            t = arith(fmt("%slong long", u), TY_INT, nunsigned > 0);
        else if (nlong)
            t = arith(fmt("%slong", u), TY_INT, nunsigned > 0);
        else if (nauto && !nint && !nsigned && !nunsigned) {
            t = type_new(TY_UNKNOWN);       /* C23's: its value's type (check.c's local_decl) */
            t->spelling = "auto";
        } else
            t = arith(nunsigned ? "unsigned int" : "int", TY_INT, nunsigned > 0);
    }
    if (is_const || is_volatile) {
        t = type_copy(t);
        t->is_const |= is_const;
        t->is_volatile |= is_volatile;
    }
    sp->type = t;
    return true;
}

/* own applied to the outermost pointer or slice of t (a function's return type) */
static struct type *apply_own(struct type *t, int own, const struct tok *at_tok)
{
    if (!own)
        return t;
    if (t->kind == TY_FUNC) {
        struct type *f = type_copy(t);
        f->base = apply_own(f->base, own, at_tok);
        return f;
    }
    if (t->kind == TY_ARRAY && (own == OWN_OWNED || own == OWN_SHARED)) {
        /* an array of owned or shared pointers or slices: the word is its elements' */
        struct type *a = type_copy(t);
        a->base = apply_own(t->base, own, at_tok);
        return a;
    }
    if (own == OWN_SHARED && t->kind != TY_PTR) {
        struct type *bare = type_copy(t);
        bare->own = OWN_NONE;
        error_at(at_tok, "'shared' applies to a pointer, not to %s", type_pc(bare));
        diag_label("what is shared is an object behind a pointer");
        if (t->kind == TY_SLICE)
            diag_help("share a struct that holds the slice as an owned Option<Slice<...>> field");
        else
            diag_help("leave out 'shared'");
        return t;
    }
    if (t->kind != TY_PTR && t->kind != TY_SLICE) {
        error_at(at_tok, "'%s' applies to a pointer or a slice, not to %s", at_tok->text, type_pc(t));
        diag_label("%s is copied, never owned or lent", type_pc(t));
        diag_help("leave out '%s'", at_tok->text);
        return t;
    }
    if (t->guard) {
        error_at(at_tok, "'%s' does not apply to a LockGuard", at_tok->text);
        diag_label("a LockGuard is what it is: a borrow mut of the value, holding the lock");
        diag_help("leave out '%s'", at_tok->text);
        return t;
    }
    if (t->kind == TY_PTR && t->base->kind == TY_FUNC) {
        error_at(at_tok, "a function pointer is not owned or borrowed");
        diag_label("'%s' of a function pointer", at_tok->text);
        diag_help("leave out '%s': a function is never released", at_tok->text);
        return t;
    }
    t = type_copy(t);
    t->own = own;
    return t;
}

/* the spelling of each Slice<T> or Option<T> in the specifiers, the
 * ownership words removed (borrow T * is const T *) */
static void lower_spec(struct spec *sp, struct type *final)
{
    struct type *outer = final;
    if (outer->kind == TY_FUNC)
        outer = outer->base;
    while (outer->kind == TY_ARRAY)     /* an array's elements have the word */
        outer = outer->base;
    for (int i = sp->first; i <= sp->last; i++) {
        struct edit *e = toks[i].edit;
        if (!e || !e->span)
            continue;
        struct type *t = e->span;
        e->span = NULL;
        /* the type the span spells, as it ended up in the declaration */
        struct type *spelled = t;
        if (t->kind == TY_SLICE && sp->own && outer->kind == TY_SLICE)
            spelled = outer;
        if (spelled->optional) {
            struct type *c = type_copy(spelled);
            c->optional = false;
            spelled = c;
        }
        if (spelled->kind == TY_SLICE) {
            slice_use(spelled, sp->first);
            edit_skip(i, e->span_to, slice_name(spelled));
        } else {
            const char *s = type_c(spelled, NULL);
            if (strchr(s, '(') || strchr(s, '['))
                s = fmt("__typeof__(%s)", s);
            edit_skip(i, e->span_to, s);
        }
        i = e->span_to;
    }
    if (sp->own_tok >= 0)
        edit_replace(sp->own_tok, (sp->own == OWN_BORROW || sp->own == OWN_SHARED) && outer->kind == TY_PTR
                                  ? "const" : "");
    if (sp->mut_tok >= 0)
        edit_replace(sp->mut_tok, "");
}

static struct type *parse_typename(void)
{
    struct spec sp;
    int first = pos;
    if (!parse_specifiers(&sp, false))
        syntax("expected %s", "a type");
    struct declarator d;
    plain_lens++;
    parse_declarator(sp.type, &d, true, tk(first)->pc);
    plain_lens--;
    struct type *t = apply_own(d.type, sp.own, sp.own_tok >= 0 ? tk(sp.own_tok) : tk(first));
    if (tk(first)->pc && sp.pcwords)
        lower_spec(&sp, t);
    return t;
}

/* the slice and owned parameters of a function declarator lowered: a slice
 * is two parameters (T *, pc_size); in a definition the parameters get
 * pc_ names and the body's prologue (lower_params_def) makes them again */
static void lower_params(struct type *f)
{
    for (int i = 0; i < f->nparams; i++) {
        struct param *p = &f->params[i];
        if (p->type->kind == TY_SLICE) {
            const char *n = p->name_tok >= 0 ? p->name : NULL;
            slice_use(p->type, p->first);
            edit_skip(p->first, p->last,
                      n ? fmt("%s *%s, pc_size %s_len", slice_elem_c(p->type), n, n)
                        : fmt("%s *, pc_size", slice_elem_c(p->type)));
        }
    }
}

/* format(printf, N, M) (or __format__(__printf__, N, M)) among the
 * attributes in tokens [from, to): N, the format's parameter, else 0 */
static int attr_format(int from, int to)
{
    for (int i = from; i + 5 < to; i++) {
        const char *w = tk(i)->text;
        if ((strcmp(w, "format") && strcmp(w, "__format__")) || !is_p(tk(i + 1), "("))
            continue;
        const char *k = tk(i + 2)->text;
        if ((strcmp(k, "printf") && strcmp(k, "__printf__")) || !is_p(tk(i + 3), ",") ||
            tk(i + 4)->kind != T_NUM)
            continue;
        return atoi(tk(i + 4)->text);
    }
    return 0;
}

/* A type as C sees one parameter of a safe declaration, lowered: a slice
 * is two (its pointer, then its length: len set) */
struct lowered {
    struct type *t;
    bool len;                   /* a slice's length */
    bool slice;                 /* a slice's pointer */
    int param;                  /* its Personal C parameter (0: the first) */
};

static int lower_for_c(const struct type *f, struct lowered *out, int max)
{
    int n = 0;
    for (int i = 0; i < f->nparams && n + 2 <= max; i++) {
        struct type *pt = f->params[i].type;
        if (pt->kind == TY_SLICE) {
            struct type *p = type_ptr(pt->base);
            out[n++] = (struct lowered){ .t = p, .slice = true, .param = i };
            out[n++] = (struct lowered){ .len = true, .param = i };
        } else {
            out[n++] = (struct lowered){ .t = pt, .param = i };
        }
    }
    return n;
}

/* one lowered parameter of a safe declaration where C has c: the same
 * type, a pointer where C has void * (what is behind it is the
 * declaration's promise), a length where C has an unsigned integer of any
 * width (a narrower one is given less than the slice holds, never more) */
static bool bind_param(const struct lowered *l, const struct type *c)
{
    if (!c)
        return false;
    if (l->len)
        return (c->kind == TY_INT && c->is_unsigned) || c->kind == TY_UNKNOWN;
    const struct type *t = l->t;
    /* C reads N elements of an array parameter: given N, never fewer */
    if (c->kind == TY_PTR && (c->fixed > 0 || t->fixed > 0))
        return t->kind == TY_PTR && t->fixed == c->fixed && type_same(t->base, c->base);
    if (t->kind == TY_PTR && c->kind == TY_PTR) {
        /* a slice's elements where C takes void * and a count: bytes,
         * so the count C reads is the slice's length */
        if (c->base && c->base->kind == TY_VOID)
            return !l->slice || (t->base && (t->base->kind == TY_INT || t->base->kind == TY_BOOL) &&
                                 t->base->spelling && strstr(t->base->spelling, "char"));
        return type_same(t->base, c->base);
    }
    if (t->kind == TY_ARRAY && c->kind == TY_PTR)
        return type_same(t->base, c->base);
    return type_same(t, c);
}

/* A safe declaration of a function C declared first (PERSONALC.md 4.1):
 * the C compiler keeps C's declaration, so lowered it must take what C's
 * takes. Refused otherwise, with the parameter that differs. */
static bool bind_check(const struct type *c, const struct type *pcf, int name_tok, int c_tok)
{
    struct lowered l[64];
    int n = lower_for_c(pcf, l, 64);
    const char *name = tk(name_tok)->text;
    int bad = -1;
    for (int i = 0; i < n && bad < 0; i++)
        if (i >= c->nparams || !bind_param(&l[i], c->params[i].type))
            bad = i;
    bool count = n == c->nparams && pcf->variadic == c->variadic;
    bool ret = type_same(pcf->base, c->base) ||
               (pcf->base && c->base && pcf->base->kind == TY_PTR && c->base->kind == TY_PTR &&
                c->base->base && c->base->base->kind == TY_VOID);
    if (bad < 0 && count && ret)
        return true;
    error_at(tk(name_tok), "the safe declaration of '%s' does not take what C's does", name);
    if (bad >= 0 && bad < c->nparams) {
        const struct lowered *b = &l[bad];
        const char *pname = pcf->params[b->param].name ? pcf->params[b->param].name : "";
        const struct type *ct = c->params[bad].type;
        bool bytes = b->slice && ct && ct->kind == TY_PTR && ct->base && ct->base->kind == TY_VOID;
        const char *mine = b->len ? "the slice's length (pc_size)" :
                           b->t->fixed > 0 ? fmt("%s[%ld]", type_c(b->t->base, NULL), b->t->fixed) :
                           type_c(b->t, NULL);
        const char *cs = ct && ct->kind == TY_PTR && ct->fixed > 0 ? fmt("%s[%ld]", type_c(ct->base, NULL), ct->fixed)
                                                                   : type_c(ct, NULL);
        diag_label("'%s' is passed as %s, where C's parameter %d is %s%s", pname, mine, bad + 1, cs,
                   bytes ? ": C counts bytes, so the slice's elements must be bytes" :
                   b->len ? ": a length is an unsigned integer" :
                   ct && ct->kind == TY_PTR && ct->fixed > 0 ? ": C reads that many, so an array of as many" : "");
    } else if (!count) {
        diag_label("as C sees it, %d parameter%s%s; C's has %d%s", n, n == 1 ? "" : "s",
                   pcf->variadic ? " and ..." : "", c->nparams, c->variadic ? " and ..." : "");
    } else {
        diag_label("it returns %s, C's %s", type_c(pcf->base, NULL), type_c(c->base, NULL));
    }
    note_at(tk(c_tok), "C declares '%s' here", name);
    diag_help("a slice is passed as a pointer and a length (an unsigned integer), a borrow as a pointer: "
              "write the parameters in C's order with the same types");
    return false;
}

/* unsafe { } in the body that starts at the '{' at t: an alias made there
 * is not one the borrow rules see */
static bool body_has_unsafe(int t)
{
    int depth = 0;
    for (int i = t; i < ntoks && toks[i].kind != T_EOF; i++) {
        if (is_kw(tk(i), K_unsafe))
            return true;
        if (is_p(tk(i), "{"))
            depth++;
        else if (is_p(tk(i), "}") && --depth == 0)
            break;
    }
    return false;
}

/* A borrowed parameter of a definition marked restrict (PERSONALC.md 6):
 * while the call lasts a borrow mut is the only way to what it reaches, and
 * what a borrow reaches is not written (4.3). That is restrict's promise,
 * so a C compiler may keep values in registers and vectorize without
 * checking for overlap. Not in a function with unsafe { } (an alias made
 * there), nor where what it reaches changes behind the rules
 * (type_restrictable). */
static bool param_restrict(const struct param *p, bool body_ok)
{
    const struct type *t = p->type;
    return body_ok && type_is_borrow(t) && !t->guard && type_restrictable(t->base);
}

static const char *lower_params_def(struct type *f, bool body_ok)
{
    const char *pro = "";
    for (int i = 0; i < f->nparams; i++) {
        struct param *p = &f->params[i];
        if (p->name_tok < 0)
            continue;
        const char *n = p->name;
        if (p->type->kind == TY_SLICE) {
            edit_skip(p->first, p->last,
                      fmt("%s *%spc_p_%s, pc_size pc_n_%s", slice_elem_c(p->type),
                          param_restrict(p, body_ok) ? "restrict " : "", n, n));
            /* an owned slice is a variable again (its release at the end);
             * a borrowed one is used as its two parameters (check.c
             * split_param): a one-line function stays one line, which
             * pecc inlines */
            if (p->type->own == OWN_OWNED)
                pro = fmt("%s __attribute__((cleanup(%s))) %s %s = { pc_p_%s, pc_n_%s };", pro,
                          release_name(p->type), slice_name(p->type), n, n, n);
        } else if (type_owns(p->type)) {
            /* an owned or shared pointer, or a struct with owned fields by
             * value: released at the end */
            if (p->type->kind == TY_PTR && type_drops(p->type->base))
                drop_use(p->type->base, p->first);
            else if (p->type->kind == TY_STRUCT)
                drop_use(p->type, p->first);
            edit_replace(p->name_tok, fmt("pc_a_%s", n));
            pro = fmt("%s __attribute__((cleanup(%s))) %s = pc_a_%s;", pro, release_name(p->type),
                      type_c(p->type, n), n);
        } else if (p->type->kind == TY_PTR && param_restrict(p, body_ok)) {
            /* C's text as written: restrict before the name of T *NAME (or
             * T *const NAME), inside the [ ] of an array parameter T NAME[N] */
            const struct tok *b = tk(p->name_tok - 1);
            if (p->type->fixed > 0) {
                if (is_p(tk(p->name_tok + 1), "["))
                    edit_post(p->name_tok + 1, "restrict ");
            } else if (is_p(b, "*") ||
                       ((is_p(b, "const") || is_p(b, "volatile")) && is_p(tk(p->name_tok - 2), "*"))) {
                edit_pre(p->name_tok, "restrict ");
            }
        }
    }
    return pro;
}

static void parse_params(struct type *f, bool pc)
{
    /* pos is after '(' */
    if (at(")")) {
        f->oldstyle = true;
        pos++;
        return;
    }
    if (at("void") && is_p(tk(pos + 1), ")")) {
        pos += 2;
        return;
    }
    push_scope();
    plain_lens++;
    for (;;) {
        if (accept("...")) {
            f->variadic = true;
            break;
        }
        int first = pos;
        struct spec sp;
        if (!parse_specifiers(&sp, false)) {
            /* K&R identifier list */
            if (cur()->kind == T_IDENT) {
                f->oldstyle = true;
                while (cur()->kind == T_IDENT) {
                    pos++;
                    if (!accept(","))
                        break;
                }
                break;
            }
            syntax("expected %s", "a parameter");
        }
        struct declarator d;
        parse_declarator(sp.type, &d, true, pc);
        skip_attributes();
        struct type *t;
        if (pc && d.type->kind == TY_ARRAY && d.type->arrlen > 0 &&
            (sp.own == OWN_BORROW || sp.own == OWN_BORROW_MUT) && !type_owns(d.type->base)) {
            /* borrow T a[N]: a pointer to N elements, lent (4.4); C's text
             * stays T a[N], const for a borrow */
            t = type_ptr(d.type->base);
            t->own = sp.own;
            t->fixed = d.type->arrlen;
        } else {
            t = apply_own(d.type, sp.own, sp.own_tok >= 0 ? tk(sp.own_tok) : tk(first));
        }
        if (t->kind == TY_ARRAY) {
            long n = t->arrlen;
            if (pc && type_owns(t) && !recovering) {
                /* C passes an array as a pointer to its first element */
                int nt = d.name_tok >= 0 ? d.name_tok : first;
                error_at(tk(nt), "an array of %s is not a parameter", type_pc(t->base));
                diag_label("C passes a pointer to its first element");
                diag_help("take borrow mut Slice<%s> to lend it, or owned Slice<%s> to give it",
                          type_pc(t->base), type_pc(t->base));
            }
            struct type *p = type_ptr(t->base);
            if (!pc && n > 0)
                p->fixed = n;           /* C's T a[N]: a safe declaration binds it to borrow T a[N] */
            t = p;
        } else if (t->kind == TY_FUNC) {
            t = type_ptr(t);
        }
        if (pc && sp.pcwords)
            lower_spec(&sp, t);
        f->params = realloc(f->params, (size_t)(f->nparams + 1) * sizeof *f->params);
        struct param *p = &f->params[f->nparams++];
        p->type = t;
        p->first = first;
        p->last = pos - 1;
        p->name_tok = d.name_tok;
        p->name = d.name_tok >= 0 ? toks[d.name_tok].text : NULL;
        if (!accept(","))
            break;
    }
    pop_scope();
    plain_lens--;
    expect(")");
}

static struct type *parse_suffix(struct type *t, bool pc, struct type **func)
{
    if (at("[")) {
        pos++;
        long n = -1;
        while (at("static") || at("const") || at("volatile") || at("restrict") ||
               at("__restrict") || at("__restrict__"))
            pos++;
        if (at("*") && is_p(tk(pos + 1), "]"))
            pos++;
        else if (!at("]")) {
            struct node *e = parse_assign();
            n = const_value(e);
            array_length(e);
        }
        expect("]");
        t = parse_suffix(t, pc, func);
        struct type *a = type_new(TY_ARRAY);
        a->base = t;
        a->arrlen = n;
        return a;
    }
    if (at("(")) {
        pos++;
        struct type *f = type_new(TY_FUNC);
        f->safe = pc;
        parse_params(f, pc);
        if (pc)
            lower_params(f);
        int attr0 = pos;
        skip_attributes();
        if (pc)
            f->format = attr_format(attr0, pos);
        f->base = parse_suffix(t, pc, func);
        if (func && !*func)
            *func = f;
        return f;
    }
    return t;
}

static bool nested_declarator(void)
{
    if (!at("("))
        return false;
    struct tok *n = tk(pos + 1);
    if (is_p(n, "*") || is_p(n, "^") || is_p(n, "(") || is_p(n, "[") ||
        is_p(n, "__attribute__"))
        return true;
    return n->kind == T_IDENT && !is_typename_start(pos + 1);
}

static void parse_declarator(struct type *base, struct declarator *d, bool abstract, bool pc)
{
    d->first = pos;
    d->name_tok = -1;
    d->func = NULL;
    struct type *t = base;
    skip_attributes();
    while (at("*") || at("^")) {
        pos++;
        t = type_ptr(t);
        for (;;) {
            if (at("const") || at("__const")) {
                t->is_const = true;
                pos++;
            } else if (at("volatile") || at("__volatile__") || at("restrict") ||
                       at("__restrict") || at("__restrict__") || at("_Atomic") ||
                       at("_Nonnull") || at("_Nullable")) {
                pos++;
            } else if (!skip_attributes()) {
                break;
            }
        }
    }
    if (nested_declarator()) {
        int start = pos;
        skip_balanced();
        struct type *func_unused = NULL;
        t = parse_suffix(t, pc, &func_unused);
        int after = pos;
        pos = start + 1;
        struct declarator in;
        parse_declarator(t, &in, abstract, pc);
        expect(")");
        pos = after;
        d->type = in.type;
        d->name_tok = in.name_tok;
        d->func = in.func ? in.func : NULL;
        d->last = pos - 1;
        return;
    }
    if (cur()->kind == T_IDENT && !is_type_word(cur()) && !is_pc_type_word(pos)) {
        d->name_tok = pos++;
    } else if (!abstract) {
        syntax("expected %s", "a name");
    }
    skip_attributes();
    struct type *func = NULL;
    t = parse_suffix(t, pc, &func);
    d->type = t;
    d->func = func;
    d->last = pos - 1;
}

/* --- declarations ---------------------------------------------------------------------- */
enum { CTX_GLOBAL, CTX_LOCAL };

static struct node *parse_declaration(int ctx, bool *was_func);

/* an array whose elements own something: a local of a constant length,
 * released element by element where its scope ends, its owned pointers
 * and slices Options (it starts zeroed) */
static void owned_array_rules(const struct type *t, struct tok *nt, bool stored)
{
    const struct type *e = t;
    bool fixed = true;
    while (e->kind == TY_ARRAY) {
        fixed = fixed && e->arrlen >= 0;
        e = e->base;
    }
    if (stored && (e->kind == TY_PTR || e->kind == TY_SLICE)) {
        error_at(nt, "an array of %s in a global or static is not supported", type_pc(e));
        diag_label("'%s' would never be released", nt->text);
        diag_help("keep it in a local variable, or in an owned Option<Slice<...>> field of a struct, and lend it on");
    } else if (!fixed && !stored) {
        error_at(nt, "an array of %s has a constant length", type_pc(e));
        diag_label("'%s' is %s", nt->text, type_pc(t));
        diag_help("give it a constant length, or allocate an owned slice: alloc_slice(%s, n)", type_pc(e));
    } else if ((e->kind == TY_PTR || e->kind == TY_SLICE) && !e->optional) {
        struct type *o = type_copy(e);
        o->optional = true;
        error_at(nt, "an array of %s: its elements start NULL", type_pc(e));
        diag_label("an owned element is an Option");
        diag_help("write %s %s[...], and compare an element with NULL before using it", type_pc(o), nt->text);
    }
}

/* rules on a declared name that need no expressions (PERSONALC.md 4.2-4.3) */
static void decl_rules(struct spec *sp, struct type *t, int name_tok, int ctx)
{
    struct tok *nt = tk(name_tok);
    if (t->kind == TY_FUNC) {
        struct type *r = t->base;
        /* an atomic is used where it is, never passed or returned by value (5.3) */
        for (int i = 0; i < t->nparams; i++)
            if (t->params[i].type->atomic) {
                struct param *p = &t->params[i];
                error_at(tk(p->name_tok >= 0 ? p->name_tok : p->first), "an Atomic<...> is not passed by value");
                diag_label("%s", type_pc(p->type));
                diag_help("pass its value (load() it), or lend the struct that holds the atomic");
            }
        if (r->atomic) {
            error_at(nt, "'%s' returns an Atomic<...>", nt->text);
            diag_label("an atomic is not returned by value");
            diag_help("return its value as %s (load() of it)", type_c(type_unqual(r), NULL));
        }
        for (int i = 0; i < t->nparams; i++) {
            struct param *p = &t->params[i];
            sync_rules(p->type, p->name_tok >= 0 ? p->name_tok : p->first, AT_PARAM);
        }
        sync_rules(r, name_tok, AT_RETURN);
        if (((r->kind == TY_PTR || r->kind == TY_SLICE) && r->own != OWN_OWNED && r->own != OWN_SHARED &&
             !r->guard && (r->own != OWN_NONE || r->kind == TY_SLICE)) || type_borrows(r)) {
            int nb = 0;
            for (int i = 0; i < t->nparams; i++) {
                struct type *p = t->params[i].type;
                if ((p->kind == TY_PTR || p->kind == TY_SLICE) &&
                    (p->own == OWN_BORROW || p->own == OWN_BORROW_MUT))
                    nb++;
            }
            /* a safe declaration of a C function with none: a borrow of what
             * lives as long as the program (Rust's &'static), read only */
            bool forever = sp->safe && !at("{") && nb == 0 && r->own == OWN_BORROW;
            if (nb != 1 && !forever) {
                error_at(nt, "'%s' returns a borrow but has %d borrowed parameters", nt->text, nb);
                diag_label("returns %s%s", type_pc(r), type_borrows(r) ? ", which holds borrows" : "");
                diag_help("only a function with exactly one borrowed parameter may return a "
                          "borrow, and it is of that parameter; return an owned value instead");
            }
        }
        return;
    }
    if (sp->storage == ST_TYPEDEF) {
        sync_rules(t, name_tok, AT_TYPEDEF);
        return;
    }
    const_atomic(t, name_tok);
    bool stored =ctx == CTX_GLOBAL || sp->storage == ST_STATIC || sp->storage == ST_EXTERN ||
                  sp->is_thread_local;
    sync_rules(t, name_tok, stored ? AT_GLOBAL : AT_LOCAL);
    if (stored && (t->kind == TY_PTR || t->kind == TY_SLICE) &&
        (t->own == OWN_OWNED || t->own == OWN_SHARED)) {
        error_at(nt, "%s global or static is not supported", t->own == OWN_OWNED ? "an owned" : "a shared");
        diag_label("'%s' would never be released", nt->text);
        diag_help("keep it in a local variable or a struct, and lend it on");
    } else if (stored && !t->guard && (t->kind == TY_SLICE || ((t->kind == TY_PTR) && t->own != OWN_NONE))) {
        error_at(nt, "a borrow may not be stored in a global or static");
        diag_label("'%s' is %s", nt->text, type_pc(t));
        diag_help("it would outlive what it borrows; pass it as a parameter instead");
    } else if (stored && type_borrows(t)) {
        error_at(nt, "a borrowing struct may not be a global or static");
        diag_label("'%s' is %s, which holds a borrow", nt->text, type_pc(t));
        diag_help("it would outlive what it borrows; keep it in a local variable");
    } else if (t->kind == TY_ARRAY && type_owns(t))
        owned_array_rules(t, nt, stored);
}

static struct node *parse_declaration(int ctx, bool *was_func)
{
    int first = pos;
    bool pc = tk(first)->pc;
    struct node *decl = node_new(N_DECL, first);
    *was_func = false;
    if (at("_Static_assert") || at("static_assert")) {
        decl->kind = N_STATICASSERT;
        pos++;
        skip_balanced();
        expect(";");
        return done(decl);
    }
    struct spec sp;
    if (!parse_specifiers(&sp, false)) {
        if (cur()->kind == T_IDENT && is_p(tk(pos + 1), "(") && !recovering) {
            /* main() { ... }: C before C99 */
            error_at(cur(), "'%s' has no return type", cur()->text);
            diag_label("C23 has no implicit int");
            diag_help("write the type it returns before its name, as in int %s(void)",
                      cur()->text);
            diag_fatal();
        }
        if (cur()->kind == T_IDENT && (tk(pos + 1)->kind == T_IDENT || is_p(tk(pos + 1), "*")) &&
            !recovering) {
            error_at(cur(), "unknown type name '%s'", cur()->text);
            diag_label("not a type declared before this line");
            diag_help("declare it first: a typedef, or the #include of the header that has it");
            diag_fatal();
        }
        syntax("expected %s", "a declaration");
    }
    if (accept(";"))
        return done(decl);
    int ndecl = 0, around_plain = plain_lens;
    struct node *around_lens = lens;
    lens = NULL;
    plain_lens = 0;
    bool bound = false;         /* a safe declaration of a C function: left out of the C */
    for (;;) {
        struct declarator d;
        parse_declarator(sp.type, &d, false, pc);
        int attr0 = pos;
        skip_attributes();
        struct type *t = apply_own(d.type, sp.own, sp.own_tok >= 0 ? tk(sp.own_tok) : tk(first));
        if (t->kind == TY_FUNC && sp.safe)
            t->safe = true;
        if (t->kind == TY_FUNC && pc && attr_format(attr0, pos))
            t->format = attr_format(attr0, pos);
        if (t->kind == TY_FUNC && !pc)
            t->safe = false;
        if (pc && sp.pcwords) {
            if (ndecl > 0) {
                error_at(tk(d.name_tok), "one declarator per declaration with Personal C's types");
                diag_label("a second declarator");
                diag_help("declare '%s' in a declaration of its own: Slice, Option, owned and "
                          "borrow apply to one name", tk(d.name_tok)->text);
            }
            lower_spec(&sp, t);
        }
        ndecl++;
        const char *name = toks[d.name_tok].text;
        int kind = sp.storage == ST_TYPEDEF ? S_TYPEDEF : t->kind == TY_FUNC ? S_FUNC : S_VAR;
        struct sym *s = ctx == CTX_GLOBAL ? lookup_here(name) : NULL;
        bool fresh = !s || s->kind != kind;
        if (fresh) {
            s = xalloc(sizeof *s);
            s->name = name;
            s->id = -1;
            s->kind = kind;
            declare(s);
        }
        /* a safe declaration of a function C declared: C's declaration
         * stays (the C compiler would refuse another type), checked
         * against this one; this one is left out of the C */
        if (!fresh && pc && sp.safe && kind == S_FUNC && !s->pc && s->type && s->type->kind == TY_FUNC &&
            t->kind == TY_FUNC && !recovering) {
            if (bind_check(s->type, t, d.name_tok, s->tok))
                bound = true;
        }
        if (!fresh && pc && s->pc && kind == S_FUNC && !recovering && type_same(s->type, t) && !s->type->oldstyle &&
            !t->oldstyle && !type_func_match(t, s->type)) {
            /* a caller goes by the one, the function by the other: what is lent would be released */
            error_at(tk(d.name_tok), "'%s' is declared with other words than before", name);
            diag_label("here %s", type_pc(t));
            note_at(tk(s->tok), "here %s", type_pc(s->type));
            diag_help("write owned, borrow, shared and Option the same in both");
        }
        /* a redeclaration: a Personal C one (a `safe` C function) wins */
        if (fresh || pc || !s->pc) {
            s->type = t;
            s->pc = pc;
            s->tok = d.name_tok;
            s->is_constexpr = sp.constexpr_;
        }
        for (int i = first; i < pos && kind == S_FUNC && pc; i++)
            s->noreturn |= !strcmp(tk(i)->text, "_Noreturn") || is_attr(i, "noreturn") || is_attr(i, "_Noreturn");
        /* a block-scope extern is a global: changed only in unsafe { } as one (4.1) */
        s->is_static = sp.storage == ST_STATIC || (sp.storage == ST_EXTERN && ctx != CTX_GLOBAL);
        if (pc && !recovering)
            decl_rules(&sp, t, d.name_tok, ctx);

        if (t->kind == TY_FUNC && at("{") && ctx == CTX_GLOBAL && ndecl == 1) {
            /* a function definition */
            *was_func = true;
            struct node *fn = node_new(N_FUNC, first);
            fn->sym = s;
            fn->type = t;
            s->defined = true;
            struct type *f = d.func ? d.func : t;
            if (!pc) {
                skip_balanced();
                return done(fn);
            }
            lens = NULL;                /* (none: a function's are its parameters') */
            fn->func = f;
            push_scope();
            for (int i = 0; i < f->nparams; i++) {
                struct param *p = &f->params[i];
                if (p->name_tok < 0)
                    continue;
                struct sym *ps = xalloc(sizeof *ps);
                ps->kind = S_VAR;
                ps->name = p->name;
                ps->type = p->type;
                ps->pc = true;
                ps->is_param = true;
                ps->tok = p->name_tok;
                ps->id = -1;
                declare(ps);
                struct node *pv = node_new(N_VAR, p->first);
                pv->sym = ps;
                pv->type = p->type;
                pv->last = p->last;
                fn->params = realloc(fn->params, (size_t)(fn->nparams + 1) * sizeof *fn->params);
                fn->params[fn->nparams++] = pv;
            }
            fn->body = parse_block();
            pop_scope();
            plain_lens = around_plain;
            return done(fn);
        }

        struct node *v = node_new(N_VAR, d.first);
        v->sym = s;
        v->type = t;
        v->first = first;
        if (accept("=")) {
            v->a = parse_initializer();
        }
        v->last = pos - 1;
        node_add(decl, v);
        if (!accept(","))
            break;
    }
    expect(";");
    decl->a = lens;
    lens = around_lens;
    plain_lens = around_plain;
    if (bound && ndecl == 1)
        edit_skip(first, pos - 1, "");
    return done(decl);
}

/* --- expressions --------------------------------------------------------------------------- */
static struct node *parse_primary(void)
{
    int first = pos;
    struct tok *c = cur();
    struct node *n;
    if (c->kind == T_NUM) {
        n = node_new(N_NUM, pos++);
        return done(n);
    }
    if (c->kind == T_CHAR) {
        n = node_new(N_CHAR, pos++);
        return done(n);
    }
    if (c->kind == T_STR) {
        n = node_new(N_STR, pos);
        while (cur()->kind == T_STR)
            pos++;
        return done(n);
    }
    bool builtin = c->pc && c->kind == T_IDENT && is_p(tk(pos + 1), "(") && !lookup(c->text);
    if (builtin && (is_kw(c, K_move) || is_kw(c, K_release) || is_kw(c, K_len) || is_kw(c, K_share))) {
        n = node_new(is_kw(c, K_move) ? N_MOVE : is_kw(c, K_release) ? N_RELEASE :
                     is_kw(c, K_share) ? N_SHARE : N_LEN, pos++);
        expect("(");
        n->a = parse_assign();
        expect(")");
        return done(n);
    }
    if (builtin && (is_kw(c, K_load) || is_kw(c, K_store) || is_kw(c, K_swap) || is_kw(c, K_compare_swap) ||
                    is_kw(c, K_fetch_add) || is_kw(c, K_fetch_sub) || is_kw(c, K_fetch_and) ||
                    is_kw(c, K_fetch_or) || is_kw(c, K_fetch_xor))) {
        /* an Atomic's built-ins: the atomic first, then the values (check.c counts them) */
        n = node_new(N_ATOMIC, pos);
        n->name = toks[pos++].text;
        expect("(");
        if (!at(")"))
            for (;;) {
                node_add(n, parse_assign());
                if (!accept(","))
                    break;
            }
        expect(")");
        return done(n);
    }
    if (builtin && (is_kw(c, K_lock) || is_kw(c, K_unlock) || is_kw(c, K_wait) || is_kw(c, K_signal) ||
                    is_kw(c, K_broadcast) || is_kw(c, K_join))) {
        /* Mutex<T>'s, Condvar's and Thread's built-ins: their arguments (check.c counts them) */
        n = node_new(N_SYNC, pos);
        n->name = toks[pos++].text;
        expect("(");
        if (!at(")"))
            for (;;) {
                node_add(n, parse_assign());
                if (!accept(","))
                    break;
            }
        expect(")");
        return done(n);
    }
    if (builtin && is_kw(c, K_spawn)) {
        /* spawn(f) or spawn(f, x) */
        n = node_new(N_SPAWN, pos++);
        expect("(");
        n->a = parse_assign();
        if (accept(","))
            n->b = parse_assign();
        expect(")");
        return done(n);
    }
    if (builtin && is_kw(c, K_from_raw)) {
        n = node_new(N_FROM_RAW, pos++);
        expect("(");
        n->a = parse_assign();
        expect(",");
        n->b = parse_assign();
        expect(")");
        return done(n);
    }
    if (builtin && is_kw(c, K_copy)) {
        /* copy(to, from): its two slices as a call's arguments (flow.c
         * checks them as it checks a call's: never one value twice) */
        n = node_new(N_COPY, pos++);
        expect("(");
        node_add(n, parse_assign());
        expect(",");
        node_add(n, parse_assign());
        expect(")");
        return done(n);
    }
    if (builtin && (is_kw(c, K_compare) || is_kw(c, K_find))) {
        /* compare(a, b), find(s, v) (4.4): slices read as a call's arguments */
        n = node_new(N_SEARCH, pos);
        n->name = c->text;
        pos++;
        expect("(");
        node_add(n, parse_assign());
        expect(",");
        node_add(n, parse_assign());
        expect(")");
        return done(n);
    }
    if (builtin && is_kw(c, K_subslice)) {
        n = node_new(N_SUBSLICE, pos++);
        expect("(");
        n->a = parse_assign();
        expect(",");
        n->b = parse_assign();
        expect(",");
        n->c = parse_assign();
        expect(")");
        return done(n);
    }
    if (builtin && (is_kw(c, K_alloc) || is_kw(c, K_alloc_slice))) {
        n = node_new(is_kw(c, K_alloc) ? N_ALLOC : N_ALLOC_SLICE, pos++);
        expect("(");
        n->tnfirst = pos;
        n->type = parse_typename();
        n->tnlast = pos - 1;
        if (n->kind == N_ALLOC_SLICE) {
            expect(",");
            n->b = parse_assign();
        }
        expect(")");
        return done(n);
    }
    if (builtin && is_kw(c, K_saturate)) {
        /* saturate(T, x) (4.9) */
        n = node_new(N_SATURATE, pos++);
        expect("(");
        n->type = parse_typename();
        expect(",");
        n->a = parse_assign();
        expect(")");
        return done(n);
    }
    if (c->kind == T_IDENT) {
        if (!strcmp(c->text, "_Generic")) {
            n = node_new(N_GENERIC, pos++);
            expect("(");
            n->a = parse_assign();
            while (accept(",")) {
                if (!accept("default"))
                    parse_typename();
                expect(":");
                node_add(n, parse_assign());
            }
            expect(")");
            return done(n);
        }
        if (!strcmp(c->text, "__builtin_va_arg") || !strcmp(c->text, "__builtin_offsetof") ||
            !strcmp(c->text, "__builtin_types_compatible_p") ||
            !strcmp(c->text, "__builtin_convertvector") || !strcmp(c->text, "__builtin_choose_expr")) {
            n = node_new(N_BUILTIN, pos++);
            n->name = c->text;
            skip_balanced();
            return done(n);
        }
        if (is_type_word(c) && strcmp(c->text, "__extension__"))
            syntax("expected %s", "an expression");
        n = node_new(N_IDENT, pos++);
        n->name = c->text;
        n->sym = lookup(c->text);
        return done(n);
    }
    if (at("(")) {
        if (is_p(tk(pos + 1), "{")) {
            n = node_new(N_STMTEXPR, pos++);
            n->a = parse_block();
            expect(")");
            return done(n);
        }
        pos++;
        n = parse_expr();
        expect(")");
        n->pf = first;
        n->pl = pos - 1;
        return n;
    }
    if (at("&&")) {
        n = node_new(N_LABELADDR, pos++);
        n->name = ident();
        return done(n);
    }
    syntax("expected %s", "an expression");
}

static struct node *parse_postfix_ops(struct node *n)
{
    for (;;) {
        int first = n->pf;
        if (at("[")) {
            struct node *x = node_new(N_INDEX, first);
            pos++;
            x->a = n;
            x->b = parse_expr();
            expect("]");
            n = done(x);
        } else if (at("(")) {
            struct node *x = node_new(N_CALL, first);
            pos++;
            x->a = n;
            if (!at(")"))
                for (;;) {
                    node_add(x, parse_assign());
                    if (!accept(","))
                        break;
                }
            expect(")");
            n = done(x);
        } else if (at(".") || at("->")) {
            struct node *x = node_new(N_MEMBER, first);
            x->op = toks[pos++].text;
            x->a = n;
            x->name = ident();
            n = done(x);
        } else if (at("++") || at("--")) {
            struct node *x = node_new(at("++") ? N_POSTINC : N_POSTDEC, first);
            pos++;
            x->a = n;
            n = done(x);
        } else {
            return n;
        }
    }
}

static struct node *parse_unary(void);

static struct node *parse_cast(void)
{
    if (at("(") && is_typename_start(pos + 1)) {
        int first = pos++;
        int tnfirst = pos;
        struct type *t = parse_typename();
        int tnlast = pos - 1;
        expect(")");
        if (at("{")) {
            struct node *n = node_new(N_COMPLIT, first);
            n->type = t;
            n->tnfirst = tnfirst;
            n->tnlast = tnlast;
            n->a = parse_initializer();
            done(n);
            return parse_postfix_ops(n);
        }
        struct node *n = node_new(N_CAST, first);
        n->type = t;
        n->tnfirst = tnfirst;
        n->tnlast = tnlast;
        n->a = parse_cast();
        return done(n);
    }
    return parse_unary();
}

static struct node *parse_unary(void)
{
    int first = pos;
    if (at("++") || at("--")) {
        int kind = at("++") ? N_PREINC : N_PREDEC;     /* before pos moves: argument order is unspecified */
        struct node *n = node_new(kind, pos++);
        n->a = parse_unary();
        return done(n);
    }
    if (at("&") || at("*") || at("+") || at("-") || at("~") || at("!") ||
        at("__real__") || at("__imag__")) {
        struct node *n = node_new(N_UNARY, pos);
        n->op = toks[pos++].text;
        n->a = parse_cast();
        return done(n);
    }
    if (at("__extension__")) {
        pos++;
        return parse_cast();
    }
    if (at("sizeof") || at("_Alignof") || at("alignof") || at("__alignof__") || at("__alignof")) {
        int kind = at("sizeof") ? N_SIZEOF : N_ALIGNOF;
        struct node *n = node_new(kind, pos++);
        if (at("(") && is_typename_start(pos + 1)) {
            int s = pos++;
            n->tnfirst = pos;
            struct type *t = parse_typename();
            n->tnlast = pos - 1;
            expect(")");
            if (at("{")) {
                /* sizeof (T){...}: a compound literal */
                pos = s;
                n->a = parse_cast();
            } else {
                n->type = t;
                n->is_typename = true;
            }
        } else {
            n->a = parse_unary();
        }
        return done(n);
    }
    (void)first;
    return parse_postfix_ops(parse_primary());
}

static int prec(const struct tok *t)
{
    if (t->kind != T_PUNCT)
        return -1;
    static const struct { const char *op; int p; } tab[] = {
        {"||", 1}, {"&&", 2}, {"|", 3}, {"^", 4}, {"&", 5}, {"==", 6}, {"!=", 6},
        {"<", 7}, {">", 7}, {"<=", 7}, {">=", 7}, {"<<", 8}, {">>", 8}, {"+", 9},
        {"-", 9}, {"*", 10}, {"/", 10}, {"%", 10}, {NULL, 0}
    };
    for (int i = 0; tab[i].op; i++)
        if (!strcmp(t->text, tab[i].op))
            return tab[i].p;
    return -1;
}

static struct node *parse_binary(int min)
{
    struct node *l = parse_cast();
    for (;;) {
        if (gt_split >= 0)
            return l;
        int p = prec(cur());
        if (p < min)
            return l;
        struct node *n = node_new(N_BINARY, l->pf);
        n->op = toks[pos++].text;
        n->a = l;
        n->b = parse_binary(p + 1);
        l = done(n);
    }
}

static struct node *parse_cond(void)
{
    struct node *c = parse_binary(1);
    if (!at("?"))
        return c;
    struct node *n = node_new(N_COND, c->pf);
    pos++;
    n->a = c;
    if (!at(":"))
        n->b = parse_expr();
    expect(":");
    n->c = parse_cond();
    return done(n);
}

static struct node *parse_assign(void)
{
    struct node *l = parse_cond();
    static const char *ops[] = {"=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "^=", "|=", NULL};
    for (int i = 0; ops[i]; i++)
        if (at(ops[i])) {
            struct node *n = node_new(N_ASSIGN, l->pf);
            n->op = toks[pos++].text;
            n->a = l;
            n->b = parse_assign();
            return done(n);
        }
    return l;
}

static struct node *parse_expr(void)
{
    struct node *l = parse_assign();
    while (at(",")) {
        struct node *n = node_new(N_COMMA, l->pf);
        pos++;
        n->a = l;
        n->b = parse_assign();
        n->op = ",";
        l = done(n);
    }
    return l;
}

static struct node *parse_initializer(void)
{
    if (!at("{"))
        return parse_assign();
    struct node *n = node_new(N_INIT, pos++);
    while (!at("}")) {
        /* designators: check.c follows them where a lock may be reached */
        int desig = pos, ndesig = 0;
        for (;; ndesig++) {
            if (at(".") && tk(pos + 1)->kind == T_IDENT) {
                pos += 2;
            } else if (at("[")) {
                pos++;
                parse_cond();
                if (accept("..."))
                    parse_cond();
                expect("]");
            } else {
                break;
            }
        }
        accept("=");
        struct node *el = parse_initializer();
        el->desig = ndesig ? desig : 0;
        el->ndesig = ndesig;
        node_add(n, el);
        if (!accept(","))
            break;
    }
    expect("}");
    return done(n);
}

/* --- statements ------------------------------------------------------------------------------- */
static struct node *cur_func;
static struct node **loops;     /* the loops and switches around */
static int nloops, cloops;

static void loop_push(struct node *n)
{
    if (nloops == cloops) {
        cloops = cloops ? 2 * cloops : 16;
        loops = realloc(loops, (size_t)cloops * sizeof *loops);
    }
    loops[nloops++] = n;
}

static bool is_decl_start(void)
{
    if (at("_Static_assert") || at("static_assert"))
        return true;
    if (at("__extension__"))
        return is_typename_start(pos + 1);
    if (at("[") && is_p(tk(pos + 1), "[")) {       /* [[...]] before a declaration, or a statement */
        int from = pos;
        skip_balanced();
        bool decl = is_decl_start();
        pos = from;
        return decl;
    }
    if (cur()->kind == T_IDENT && is_p(tk(pos + 1), ":") && !is_type_word(cur()))
        return false;   /* a label */
    return is_typename_start(pos);
}

static struct node *parse_block(void)
{
    struct node *b = node_new(N_BLOCK, pos);
    expect("{");
    push_scope();
    while (!at("}")) {
        if (cur()->kind == T_EOF)
            syntax("expected '%s'", "}");
        if (is_decl_start()) {
            bool f;
            node_add(b, parse_declaration(CTX_LOCAL, &f));
        } else {
            node_add(b, parse_stmt());
        }
    }
    pos++;
    pop_scope();
    return done(b);
}

static struct node *parse_stmt(void)
{
    if (at("[") && is_p(tk(pos + 1), "["))
        skip_attributes();
    int first = pos;
    struct tok *c = cur();
    struct node *n;
    if (at("{"))
        return parse_block();
    if (is_kw(c, K_unsafe)) {
        n = node_new(N_UNSAFE, pos);
        edit_replace(pos++, "");
        unsafe_depth++;
        n->a = parse_block();
        unsafe_depth--;
        return done(n);
    }
    if (c->kind == T_IDENT && is_p(tk(pos + 1), ":") && !is_type_word(c) &&
        strcmp(c->text, "default")) {
        n = node_new(N_LABEL, pos);
        n->name = c->text;
        pos += 2;
        skip_attributes();
        if (cur_func) {
            cur_func->labels = realloc(cur_func->labels, (size_t)(cur_func->nlabels + 1) * sizeof(struct node *));
            cur_func->labels[cur_func->nlabels++] = n;
        }
        if (at("}"))
            return done(n);
        bool f;
        n->a = is_decl_start() ? parse_declaration(CTX_LOCAL, &f) : parse_stmt();
        return done(n);
    }
    if (c->kind != T_IDENT && c->kind != T_PUNCT)
        goto expr;
    if (accept(";"))
        return done(node_new(N_EMPTY, first));
    if (at("if")) {
        n = node_new(N_IF, pos++);
        expect("(");
        n->a = parse_expr();
        expect(")");
        n->b = parse_stmt();
        if (accept("else"))
            n->c = parse_stmt();
        return done(n);
    }
    if (at("while") || at("switch")) {
        int kind = at("while") ? N_WHILE : N_SWITCH;
        n = node_new(kind, pos++);
        expect("(");
        n->a = parse_expr();
        expect(")");
        loop_push(n);
        n->b = parse_stmt();
        nloops--;
        return done(n);
    }
    if (at("do")) {
        n = node_new(N_DO, pos++);
        loop_push(n);
        n->b = parse_stmt();
        nloops--;
        expect("while");
        expect("(");
        n->a = parse_expr();
        expect(")");
        expect(";");
        return done(n);
    }
    if (at("for")) {
        n = node_new(N_FOR, pos++);
        expect("(");
        push_scope();
        if (is_decl_start()) {
            bool f;
            n->a = parse_declaration(CTX_LOCAL, &f);
        } else {
            if (!at(";"))
                n->a = parse_expr();
            expect(";");
        }
        if (!at(";"))
            n->b = parse_expr();
        expect(";");
        if (!at(")"))
            n->c = parse_expr();
        expect(")");
        loop_push(n);
        n->d = parse_stmt();
        nloops--;
        pop_scope();
        return done(n);
    }
    if (at("case")) {
        n = node_new(N_CASE, pos++);
        n->a = parse_cond();
        if (accept("..."))
            n->c = parse_cond();
        expect(":");
        for (int i = nloops - 1; i >= 0; i--)
            if (loops[i]->kind == N_SWITCH) {
                n->target = loops[i];
                break;
            }
        if (!at("}"))
            n->b = parse_stmt();
        return done(n);
    }
    if (at("default") && is_p(tk(pos + 1), ":")) {
        n = node_new(N_DEFAULT, pos);
        pos += 2;
        for (int i = nloops - 1; i >= 0; i--)
            if (loops[i]->kind == N_SWITCH) {
                n->target = loops[i];
                break;
            }
        if (!at("}"))
            n->b = parse_stmt();
        return done(n);
    }
    if (at("goto")) {
        n = node_new(N_GOTO, pos++);
        if (accept("*"))
            n->a = parse_expr();
        else
            n->name = ident();
        expect(";");
        if (cur_func && !n->a) {
            cur_func->gotos = realloc(cur_func->gotos, (size_t)(cur_func->ngotos + 1) * sizeof(struct node *));
            cur_func->gotos[cur_func->ngotos++] = n;
        }
        return done(n);
    }
    if (at("break") || at("continue")) {
        bool brk = at("break");
        n = node_new(brk ? N_BREAK : N_CONTINUE, pos++);
        for (int i = nloops - 1; i >= 0; i--)
            if (brk || loops[i]->kind != N_SWITCH) {
                n->target = loops[i];
                break;
            }
        expect(";");
        return done(n);
    }
    if (at("return")) {
        n = node_new(N_RETURN, pos++);
        if (!at(";"))
            n->a = parse_expr();
        expect(";");
        return done(n);
    }
    if (at("__asm__") || at("asm") || at("__asm")) {
        n = node_new(N_ASM, pos++);
        while (at("volatile") || at("__volatile__") || at("goto") || at("inline"))
            pos++;
        skip_balanced();
        expect(";");
        return done(n);
    }
expr:
    n = node_new(N_EXPR, first);
    n->a = parse_expr();
    expect(";");
    return done(n);
}

/* --- the unit ------------------------------------------------------------------------------------ */
static void add_unit(struct node *n)
{
    unit = realloc(unit, (size_t)(nunit + 1) * sizeof *unit);
    unit[nunit++] = n;
}

void parse_reset(void)
{
    unit = NULL;
    nunit = 0;
    header_mode = false;
    pos = unsafe_depth = 0;
    gt_split = -1;
    recovering = false;
    scope = NULL;
    global_scope = (struct scope){ 0 };
    memset(ghash, 0, sizeof ghash);
    gover = NULL;
    ngover = 0;
    cur_func = NULL;
    lens = NULL;
    nloops = plain_lens = 0;
}

void parse_unit(void)
{
    scope = &global_scope;
    pos = 0;
    /* the prelude's (emit.c): the type of len() */
    struct sym *ps = xalloc(sizeof *ps);
    ps->kind = S_TYPEDEF;
    ps->name = intern("pc_size", 7);
    ps->type = arith("unsigned long", TY_INT, true);
    ps->type->tdname = ps->name;
    ps->pc = true;
    ps->id = -1;
    declare(ps);
    while (cur()->kind != T_EOF) {
        int first = pos;
        if (accept(";"))
            continue;
        if (at_kw(K_unsafe)) {
            error_at(cur(), "unsafe { } outside a function");
            diag_label("at file level");
            diag_help("unsafe { } is a statement: put it inside a function's body");
            diag_fatal();
        }
        bool pc = cur()->pc;
        recovering = !pc;
        int jumped = 0;
        if (!pc)
            jumped = setjmp(recover);
        if (jumped) {
            /* plain C this parser cannot follow: skipped to its end, copied out as it is */
            pos = first;
            int depth = 0;
            while (cur()->kind != T_EOF) {
                if (at("(") || at("[") || at("{"))
                    depth++;
                else if (at(")") || at("]") || at("}")) {
                    depth--;
                    if (depth == 0 && at("}") && !is_p(tk(pos + 1), ";") && !is_p(tk(pos + 1), "*") &&
                        (tk(pos + 1)->kind != T_IDENT || is_typename_start(pos + 1))) {     /* a function's body */
                        pos++;
                        break;
                    }
                } else if (depth <= 0 && at(";")) {
                    pos++;
                    break;
                }
                pos++;
            }
            while (scope != &global_scope)
                scope = scope->up;
            unsafe_depth = plain_lens = 0;
            lens = NULL;
            gt_split = -1;
            continue;
        }
        bool f;
        struct node *fnode = node_new(N_FUNC, first);
        cur_func = fnode;
        struct node *n = parse_declaration(CTX_GLOBAL, &f);
        if (f) {
            n->labels = fnode->labels;
            n->nlabels = fnode->nlabels;
            n->gotos = fnode->gotos;
            n->ngotos = fnode->ngotos;
        }
        cur_func = NULL;
        recovering = false;
        add_unit(n);
    }
    /* its parameters as the body has them: at the end, for what releases one
     * goes by its struct's fields, which may come after the function */
    for (int u = 0; u < nunit; u++)
        if (unit[u]->func) {
            int lbrace = unit[u]->body->first;
            const char *pro = lower_params_def(unit[u]->func, !body_has_unsafe(lbrace));
            if (*pro)
                edit_post(lbrace, pro);
        }
}
