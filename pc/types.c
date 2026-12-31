/* C's types with Personal C's added (pc.h): how they compare, how they are
 * written in plain C (lowered) and in messages (as Personal C writes them). */
#include "pc.h"

#include <ctype.h>
#include <string.h>

struct type *type_new(int kind)
{
    struct type *t = xalloc(sizeof *t);
    t->kind = kind;
    t->arrlen = -1;
    return t;
}

struct type *type_copy(const struct type *t)
{
    struct type *n = xalloc(sizeof *n);
    *n = *t;
    return n;
}

struct type *type_ptr(struct type *base)
{
    struct type *t = type_new(TY_PTR);
    t->base = base;
    return t;
}

bool type_is_ptr(const struct type *t)
{
    return t && (t->kind == TY_PTR || t->kind == TY_NULLPTR);
}

struct type *type_func_of(struct type *t)
{
    if (!t)
        return NULL;
    if (t->kind == TY_FUNC)
        return t;
    if (t->kind == TY_PTR && t->base && t->base->kind == TY_FUNC)
        return t->base;
    return NULL;
}

bool type_is_func_ptr(const struct type *t)
{
    return t && t->kind == TY_PTR && t->base && t->base->kind == TY_FUNC;
}

struct type *type_unqual(const struct type *t)
{
    struct type *n = type_copy(t);
    n->is_const = n->is_volatile = false;
    return n;
}

/* the same type, qualifiers and ownership of the outermost level aside */
bool type_same(const struct type *a, const struct type *b)
{
    if (a == b)
        return true;
    if (!a || !b)
        return false;
    if (a->kind == TY_UNKNOWN || b->kind == TY_UNKNOWN)
        return true;
    if (a->kind != b->kind || a->atomic != b->atomic)
        return false;
    switch (a->kind) {
    case TY_INT:
    case TY_FLOAT:
    case TY_VOID:
    case TY_BOOL:
        return a->spelling && b->spelling && strcmp(a->spelling, b->spelling) == 0;
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM:
        /* (one of another scope, not defined there, is taken as the same; two defined ones are not) */
        return a->tag == b->tag ||
               (a->tag && b->tag && a->tag->name && b->tag->name && !(a->tag->complete && b->tag->complete) &&
                strcmp(a->tag->name, b->tag->name) == 0);
    case TY_PTR:
    case TY_ARRAY:
    case TY_SLICE:
    case TY_MUTEX:
        return type_same(a->base, b->base) && a->base->is_const == b->base->is_const;
    case TY_FUNC:
        if (a->nparams != b->nparams || a->variadic != b->variadic)
            return false;
        for (int i = 0; i < a->nparams; i++)
            if (!type_same(a->params[i].type, b->params[i].type))
                return false;
        return type_same(a->base, b->base);
    }
    return true;
}

struct field *type_field(const struct type *t, const char *name)
{
    if (!t || (t->kind != TY_STRUCT && t->kind != TY_UNION) || !t->tag)
        return NULL;
    for (int i = 0; i < t->tag->nfields; i++)
        if (t->tag->fields[i].name && strcmp(t->tag->fields[i].name, name) == 0)
            return &t->tag->fields[i];
    return NULL;
}

static const char *base_c(const struct type *t)
{
    if (t->tdname)
        return t->tdname;
    switch (t->kind) {
    case TY_STRUCT:
    case TY_UNION:
    case TY_ENUM: {
        const char *kw = t->kind == TY_STRUCT ? "struct" : t->kind == TY_UNION ? "union" : "enum";
        return t->tag && t->tag->name ? fmt("%s %s", kw, t->tag->name) : kw;
    }
    case TY_NULLPTR:
        return "void *";
    default:
        return t->spelling ? t->spelling : "int";
    }
}

static const char *join(const char *a, const char *b)
{
    if (!*b)
        return a;
    if (*b == '[' || *b == '(' || *a == 0)
        return fmt("%s%s", a, b);
    return fmt("%s %s", a, b);
}

static const char *cdecl(const struct type *t, const char *inner);

static const char *params_c(const struct type *f)
{
    if (f->oldstyle && !f->nparams)
        return "";
    if (!f->nparams)
        return f->variadic ? "..." : "void";
    const char *s = "";
    for (int i = 0; i < f->nparams; i++) {
        const struct type *p = f->params[i].type;
        const char *one;
        if (p->kind == TY_SLICE)
            one = fmt("%s *, pc_size", slice_elem_c(p));
        else
            one = cdecl(p, "");
        s = i ? fmt("%s, %s", s, one) : one;
    }
    return f->variadic ? fmt("%s, ...", s) : s;
}

static const char *cdecl(const struct type *t, const char *inner)
{
    switch (t->kind) {
    case TY_PTR: {
        const char *s = fmt("*%s%s", t->is_const ? "const" : "",
                            t->is_const && *inner ? " " : "");
        s = fmt("%s%s", s, inner);
        const struct type *b = t->base;
        if (b->kind == TY_ARRAY || b->kind == TY_FUNC)
            s = fmt("(%s)", s);
        /* what a borrow or a shared pointer points at is read only */
        if ((t->own == OWN_BORROW || t->own == OWN_SHARED) && !b->is_const && b->kind != TY_FUNC) {
            struct type *c = type_copy(b);
            c->is_const = true;
            b = c;
        }
        return cdecl(b, s);
    }
    case TY_ARRAY:
        return cdecl(t->base, t->arrlen >= 0 ? fmt("%s[%ld]", inner, t->arrlen) : fmt("%s[]", inner));
    case TY_FUNC:
        return cdecl(t->base, fmt("%s(%s)", inner, params_c(t)));
    case TY_SLICE:
        return join(fmt("%s%s", t->is_const ? "const " : "", slice_name(t)), inner);
    default:
        return join(fmt("%s%s%s", t->is_const ? "const " : "", t->is_volatile ? "volatile " : "",
                        base_c(t)), inner);
    }
}

const char *type_c(const struct type *t, const char *name)
{
    return cdecl(t, name ? name : "");
}

static const char *elem_c(const struct type *t)
{
    const struct type *e = t->base;
    if ((t->own == OWN_BORROW || t->own == OWN_NONE) && !e->is_const) {
        struct type *c = type_copy(e);
        c->is_const = true;
        e = c;
    }
    return type_c(e, NULL);
}

/* a slice's element as C names it, so that `*name` can follow (one that
 * is written around its name, a pointer to a function or an array, in __typeof__) */
const char *slice_elem_c(const struct type *t)
{
    const char *e = elem_c(t);
    return strchr(e, '(') && strncmp(e, "__typeof", 8) ? fmt("__typeof__(%s)", e) : e;
}

/* prefix + the C spelling e as a name: "const int" "const_int", "Job *" "Job_p",
 * "int (*)(int)" "int_l_p_r_l_int_r" */
static const char *mangle(const char *prefix, const char *e)
{
    char *m = xalloc(strlen(prefix) + strlen(e) * 2 + 16);
    char *o = m + sprintf(m, "%s", prefix);
    bool sep = false;
    for (const char *p = e; *p; p++) {
        if (isalnum((unsigned char)*p)) {
            if (sep && o[-1] != '_')
                *o++ = '_';
            *o++ = *p;
            sep = false;
        } else if (*p == '*') {
            if (o[-1] != '_')
                *o++ = '_';
            *o++ = 'p';
            sep = true;
        } else if (strchr("().", *p)) {
            if (o[-1] != '_')
                *o++ = '_';
            *o++ = *p == '(' ? 'l' : *p == ')' ? 'r' : 'd';
            sep = true;
        } else {
            sep = true;
        }
    }
    *o = 0;
    return m;
}

const char *slice_name(const struct type *t)
{
    return mangle("pc_slice_", elem_c(t));
}

bool type_drops(const struct type *t)
{
    if (t && t->kind == TY_MUTEX)
        return type_owns(t->base);      /* its value released with it */
    if (!t || t->kind != TY_STRUCT || !t->tag || !t->tag->complete)
        return false;
    struct tagdef *d = t->tag;
    if (d->drops >= 2)
        return d->drops == 3;
    if (d->drops == 1)
        return false;               /* a struct reached again inside itself: by value it cannot be */
    d->drops = 1;
    bool any = false;
    for (int i = 0; i < d->nfields; i++)
        if (type_owns(d->fields[i].type))
            any = true;
    d->drops = any ? 3 : 2;
    return any;
}

/* a borrow: borrow (mut) T *, or a slice that is not owned */
bool type_is_borrow(const struct type *t)
{
    return t && ((t->kind == TY_PTR && (t->own == OWN_BORROW || t->own == OWN_BORROW_MUT)) ||
                 (t->kind == TY_SLICE && t->own != OWN_OWNED));
}

/* a borrowing struct (PERSONALC.md 4.3): one with a borrow among its
 * fields, in a struct or an array field at any depth (by value: a struct
 * cannot hold itself); mut: a borrow mut among them */
static bool borrows1(const struct type *t, bool mut)
{
    if (!t)
        return false;
    if (t->kind == TY_ARRAY || t->kind == TY_MUTEX)
        return (type_is_borrow(t->base) && (!mut || t->base->own == OWN_BORROW_MUT)) || borrows1(t->base, mut);
    if (t->kind != TY_STRUCT || !t->tag || !t->tag->complete)
        return false;
    for (int i = 0; i < t->tag->nfields; i++) {
        const struct type *f = t->tag->fields[i].type;
        if (type_is_borrow(f) && !f->guard && (!mut || f->own == OWN_BORROW_MUT))
            return true;
        if (borrows1(f, mut))
            return true;
    }
    return false;
}

bool type_borrows(const struct type *t)
{
    return borrows1(t, false);
}

bool type_borrows_mut(const struct type *t)
{
    return borrows1(t, true);
}

/* one value's type as another's for a function pointer or another
 * declaration: C's type, and Personal C's words (owned, borrow, shared,
 * Option) at every level, and an array parameter's length */
bool type_match(const struct type *a, const struct type *b)
{
    if (!type_same(a, b))
        return false;
    if (!a || !b || a->kind == TY_UNKNOWN || b->kind == TY_UNKNOWN)
        return true;
    return a->own == b->own && a->optional == b->optional && a->guard == b->guard && a->fixed == b->fixed &&
           (a->kind != TY_PTR || !a->base || !b->base || a->base->is_const == b->base->is_const) &&
           type_words(a->base, b->base, false);
}

/* a function given to a function pointer: the same parameters and result,
 * each with the same words (an owned parameter where the pointer lends one
 * would release what it was lent) */
bool type_func_match(const struct type *to, const struct type *from)
{
    if (to->nparams != from->nparams || to->variadic != from->variadic || to->oldstyle != from->oldstyle)
        return false;
    for (int i = 0; i < to->nparams; i++)
        if (!type_match(to->params[i].type, from->params[i].type))
            return false;
    return type_match(to->base, from->base);
}

/* what a pointer or a slice reaches, given as another's (of one C type:
 * type_same): its words the same at every level, or an owner would be read
 * or stored as a raw pointer and a raw one as an owner. Only read (ro), an
 * owner or a borrow may be seen as raw, and what is never NULL as Option. */
bool type_words(const struct type *to, const struct type *from, bool ro)
{
    if (!to || !from || to == from || to->kind != from->kind)
        return true;
    if (to->kind == TY_FUNC)
        return to->safe == from->safe ? !to->safe || type_func_match(to, from) : ro && !to->safe;
    if (to->kind == TY_PTR || to->kind == TY_SLICE) {
        if (ro && to->kind == TY_PTR && to->own == OWN_NONE && to->base->kind != TY_FUNC)
            return true;
        if (to->own != from->own || (to->own != OWN_NONE && to->optional != from->optional && !(ro && to->optional)))
            return false;
    }
    if (to->kind == TY_ARRAY && to->arrlen != from->arrlen)
        return false;                   /* indexed as if it were as long */
    return (to->kind != TY_PTR && to->kind != TY_SLICE && to->kind != TY_ARRAY && to->kind != TY_MUTEX) ||
           type_words(to->base, from->base, ro);
}

bool type_owns(const struct type *t)
{
    if (!t)
        return false;
    if ((t->kind == TY_PTR || t->kind == TY_SLICE) && t->own == OWN_OWNED)
        return true;
    if (t->kind == TY_PTR && t->own == OWN_SHARED)
        return true;                /* one owner of the count */
    if (t->kind == TY_ARRAY)
        return type_owns(t->base);  /* each element released with it */
    return type_drops(t);
}

/* an owned slice whose elements are owners themselves: pointers or slices */
bool type_owners(const struct type *t)
{
    return t->kind == TY_SLICE && t->own == OWN_OWNED && (t->base->kind == TY_PTR || t->base->kind == TY_SLICE) &&
           type_owns(t->base);
}

/* the end of the name of what releases t (or its elements): how its slices' elements are
 * released, which C's type does not say (Slice<T *> and Slice<owned Option<T *>> are one there) */
static const char *of_owners(const struct type *t)
{
    while (t->kind == TY_ARRAY || t->kind == TY_MUTEX)
        t = t->base;
    return type_owners(t) ? fmt("_of_%s", release_name(t->base)) : "";
}

const char *drop_name(const struct type *st)
{
    if (st->kind == TY_SLICE)
        return release_name(st);
    struct type *u = type_unqual(st);
    u->tdname = NULL;               /* one name for the struct, however it was reached */
    return fmt("%s%s", mangle(st->kind == TY_ARRAY ? "pc_drop_array_" : "pc_drop_", type_c(u, NULL)), of_owners(st));
}

const char *release_name(const struct type *t)
{
    if (t->kind == TY_SLICE)
        return fmt("%s_release%s", slice_name(t), of_owners(t));
    if (type_is_thread(t))
        return "pc_release_thread";     /* joined (5.2) */
    if (t->kind == TY_PTR && t->own == OWN_SHARED)     /* the last owner drops and frees (4.6) */
        return type_drops(t->base) ? fmt("%s_s", drop_name(t->base)) : "pc_release_shared";
    if (t->kind == TY_PTR && type_drops(t->base))
        return fmt("%s_p", drop_name(t->base));
    if (t->kind == TY_STRUCT || t->kind == TY_MUTEX || t->kind == TY_ARRAY)
        return drop_name(t);
    return "pc_release_ptr";
}

/* a function's type as Personal C writes it, each parameter with its
 * words; ptr: a pointer to one */
static const char *func_pc(const struct type *f, bool ptr)
{
    const char *ps = "";
    for (int i = 0; i < f->nparams; i++)
        ps = fmt("%s%s%s", ps, i ? ", " : "", type_pc(f->params[i].type));
    if (f->variadic)
        ps = fmt("%s%s...", ps, f->nparams ? ", " : "");
    else if (!f->nparams)
        ps = "void";
    return fmt("%s %s(%s)", type_pc(f->base), ptr ? "(*)" : "", ps);
}

const char *type_pc(const struct type *t)
{
    if (!t)
        return "?";
    const char *own = t->own == OWN_OWNED ? "owned " : t->own == OWN_SHARED ? "shared " :
                      t->own == OWN_BORROW ? "borrow " :
                      t->own == OWN_BORROW_MUT ? "borrow mut " : "";
    const char *s;
    switch (t->kind) {
    case TY_PTR:
        if (t->guard)
            return fmt("LockGuard<%s>", type_pc(t->base));
        if (t->base->kind == TY_FUNC)
            s = func_pc(t->base, true);
        else if (t->fixed > 0)
            s = fmt("%s[%ld]", type_pc(t->base), t->fixed);
        else
            s = fmt("%s *", type_pc(t->base));
        break;
    case TY_SLICE:
        s = fmt("Slice<%s>", type_pc(t->base));
        break;
    case TY_MUTEX:
        s = fmt("%sMutex<%s>", t->is_const ? "const " : "", type_pc(t->base));
        break;
    case TY_COND:
        s = t->is_const ? "const Condvar" : "Condvar";
        break;
    case TY_THREAD:
        s = "Thread";
        break;
    case TY_ARRAY: {
        /* the outer length first, as C writes it: int[2][4] */
        const char *b = type_pc(t->base), *dims = t->base->kind == TY_ARRAY ? strchr(b, '[') : NULL;
        const char *n = t->arrlen >= 0 ? fmt("[%ld]", t->arrlen) : "[]";
        s = dims ? fmt("%.*s%s%s", (int)(dims - b), b, n, dims) : fmt("%s%s", b, n);
        break;
    }
    case TY_FUNC:
        s = func_pc(t, false);
        break;
    default:
        if (t->atomic) {
            struct type *v = type_unqual(t);
            v->atomic = false;
            s = fmt("%sAtomic<%s>", t->is_const ? "const " : "", type_c(v, NULL));
            break;
        }
        s = type_c(t, NULL);
        break;
    }
    /* the ownership word first, as it is written: borrow Option<Slice<int>> (PERSONALC.md 4.5) */
    if (t->optional)
        s = fmt("Option<%s>", s);
    if (t->kind == TY_PTR && t->base->kind == TY_FUNC)
        return s;
    return fmt("%s%s", own, s);
}

/* --- Sendable and Shareable (PERSONALC.md 5.1) --------------------------------------
 * Worked out from the type as Rust's Send and Sync are. A struct reached
 * again inside itself (through an owned pointer) is taken as yes while it
 * is worked out, as Rust's auto traits are; a yes that leaned on a struct
 * still being worked out further out is not remembered (that one may yet
 * be no). */
#define NOT_LEANED (1 << 30)
static int thread_depth;                    /* structs being worked out */
static int thread_leaned = NOT_LEANED;      /* the outermost of them a yes leaned on */

static bool thread_ok(const struct type *t, int k, const char *path, struct thread_why *why);

void types_reset(void)
{
    thread_depth = 0;
    thread_leaned = NOT_LEANED;
}

/* the path to a field: "p", "in.p", "next->p" */
static const char *field_path(const char *path, const char *name)
{
    size_t n = strlen(path);
    if (!n || (n >= 2 && !strcmp(path + n - 2, "->")))
        return fmt("%s%s", path, name);
    return fmt("%s.%s", path, name);
}

static bool struct_ok(const struct type *t, int k, const char *path, struct thread_why *why)
{
    struct tagdef *d = t->tag;
    int *st = &d->thread[k];
    if (*st == 2)
        return true;
    if (*st >= 3) {
        if (*st - 3 < thread_leaned)
            thread_leaned = *st - 3;
        return true;
    }
    if (*st == 1) {             /* no: the field remembered says why */
        if (!why)
            return false;
        struct field *f = &d->fields[d->thread_bad[k]];
        return thread_ok(f->type, k, field_path(path, f->name), why);
    }
    int depth = thread_depth++, outer = thread_leaned;
    *st = 3 + depth;
    thread_leaned = NOT_LEANED;
    bool ok = true;
    for (int i = 0; ok && i < d->nfields; i++)
        if (!thread_ok(d->fields[i].type, k, field_path(path, d->fields[i].name), why)) {
            ok = false;
            d->thread_bad[k] = i;
        }
    thread_depth--;
    *st = !ok ? 1 : thread_leaned >= depth ? 2 : 0;
    if (thread_leaned < depth && thread_leaned < outer)
        outer = thread_leaned;
    thread_leaned = outer;
    return ok;
}

/* k: 0 Sendable, 1 Shareable (one table for both so far: 5.1) */
static bool thread_ok(const struct type *t, int k, const char *path, struct thread_why *why)
{
    const char *what = "a type pecc does not follow";
    if (t) {
        switch (t->kind) {
        case TY_INT:
        case TY_FLOAT:
        case TY_BOOL:
        case TY_ENUM:           /* Atomic<T> too: T is one of these */
        case TY_NULLPTR:
            return true;
        case TY_PTR:
            if (t->guard)
                what = "a LockGuard";       /* its lock is this thread's */
            else if (t->base && t->base->kind == TY_THREAD)
                what = "a Thread";          /* no thread waits for itself */
            else if (t->base && t->base->kind == TY_FUNC)
                what = "a function pointer";
            else if (t->own == OWN_BORROW || t->own == OWN_BORROW_MUT)
                what = "a borrow";          /* a borrow never leaves its scope */
            else if (t->own == OWN_OWNED || t->own == OWN_SHARED) {
                bool st = t->base->kind == TY_STRUCT || t->base->kind == TY_UNION;
                const char *in = st ? (*path ? fmt("%s->", path) : "") : fmt("*%s", path);
                if (t->own == OWN_OWNED)
                    return thread_ok(t->base, k, in, why);
                /* shared: every owner's thread reads the object, and the
                 * last one's drops it */
                return thread_ok(t->base, 0, in, why) && thread_ok(t->base, 1, in, why);
            } else
                what = "a raw pointer";
            break;
        case TY_SLICE:
            if (t->own == OWN_OWNED)
                return thread_ok(t->base, k, fmt("%s[i]", path), why);
            what = "a borrow";
            break;
        case TY_ARRAY:
            return thread_ok(t->base, k, fmt("%s[i]", path), why);
        case TY_MUTEX: {        /* both when T is Sendable: one thread at a time has the value */
            struct thread_why in;
            if (thread_ok(t->base, 0, "", &in))
                return true;
            what = *in.path ? fmt("%s, whose value's %s", type_pc(t), thread_why_text(&in))
                            : fmt("%s, whose value is %s", type_pc(t), in.what);
            break;
        }
        case TY_COND:
            return true;
        case TY_STRUCT:
        case TY_UNION:
            if (t->tag && t->tag->complete)
                return struct_ok(t, k, path, why);
            what = fmt("%s, declared but not defined: its fields are not known", type_pc(t));
            break;
        case TY_VOID:
            what = "void: what it holds is not known";
            break;                      /* (a Thread and a function are always behind a pointer: above) */
        }
    }
    if (why) {
        why->path = path;
        why->what = what;
        why->type = t;
    }
    return false;
}

bool type_sendable(const struct type *t, struct thread_why *why)
{
    return thread_ok(t, 0, "", why);
}

bool type_shareable(const struct type *t, struct thread_why *why)
{
    return thread_ok(t, 1, "", why);
}

const char *thread_why_text(const struct thread_why *why)
{
    const char *p = why->path;
    if (!*p)
        return fmt("it is %s", why->what);
    if (*p == '[')
        return fmt("element %s is %s", p, why->what);
    if (!strcmp(p, "*"))
        return fmt("what it points at is %s", why->what);
    if (*p == '*')
        return fmt("'%s' is %s", p, why->what);
    return fmt("field '%s' is %s", p, why->what);
}

bool type_holds_atomic(const struct type *t)
{
    if (!t)
        return false;
    if (t->atomic)
        return true;
    if (t->kind == TY_ARRAY)
        return type_holds_atomic(t->base);
    if ((t->kind == TY_STRUCT || t->kind == TY_UNION) && t->tag)
        for (int i = 0; i < t->tag->nfields; i++)
            if (type_holds_atomic(t->tag->fields[i].type))
                return true;
    return false;
}

const char *type_sync_held(const struct type *t)
{
    if (!t)
        return NULL;
    if (t->atomic)
        return "an atomic";
    if (t->kind == TY_MUTEX)
        return "a Mutex";
    if (t->kind == TY_COND)
        return "a Condvar";
    if (t->kind == TY_ARRAY)
        return type_sync_held(t->base);
    if ((t->kind == TY_STRUCT || t->kind == TY_UNION) && t->tag)
        for (int i = 0; i < t->tag->nfields; i++) {
            const char *s = type_sync_held(t->tag->fields[i].type);
            if (s)
                return s;
        }
    return NULL;
}

const char *mutex_name(const struct type *value)
{
    return mangle("pc_mutex_", type_c(type_unqual(value), NULL));
}

bool type_is_thread(const struct type *t)
{
    return t && t->kind == TY_PTR && t->own == OWN_OWNED && t->base && t->base->kind == TY_THREAD;
}

bool type_is_threads(const struct type *t)
{
    if (!t || !((t->kind == TY_SLICE && t->own == OWN_OWNED) || t->kind == TY_ARRAY))
        return false;
    while (t->kind == TY_ARRAY || t->kind == TY_SLICE)
        t = t->base;
    return type_is_thread(t);
}

/* an array of variable length, or an array of them: C gives it no initializer */
bool type_has_vla(const struct type *t)
{
    for (; t && t->kind == TY_ARRAY; t = t->base)
        if (t->arrlen < 0)
            return true;
    return false;
}

/* What a borrowed parameter reaches, as far as it may be marked restrict in
 * C (PERSONALC.md 6): data the borrow rules (4.3) keep to that one borrow
 * while the call lasts. Not what changes behind a read-only borrow or
 * another owner's back (Mutex, Condvar, Atomic, volatile, shared counts, a
 * Thread), nor what the front does not follow (raw pointers, void, a
 * struct declared but not defined). A struct reached again inside itself
 * (a list through owned pointers) is taken as yes while it is worked out. */
static bool restrictable1(const struct type *t, const struct tagdef **seen, int nseen)
{
    if (!t || t->is_volatile || t->atomic || t->guard || nseen >= 64)
        return false;
    switch (t->kind) {
    case TY_INT:
    case TY_FLOAT:
    case TY_BOOL:
    case TY_ENUM:
        return true;
    case TY_PTR:
        if (t->base && t->base->kind == TY_FUNC)
            return true;                /* code: nothing of it is changed */
        if (t->own == OWN_OWNED || t->own == OWN_BORROW || t->own == OWN_BORROW_MUT)
            return restrictable1(t->base, seen, nseen);
        return false;                   /* shared (a count every owner changes), raw */
    case TY_SLICE:
    case TY_ARRAY:
        return restrictable1(t->base, seen, nseen);
    case TY_STRUCT:
    case TY_UNION:
        if (!t->tag || !t->tag->complete)
            return false;
        for (int i = 0; i < nseen; i++)
            if (seen[i] == t->tag)
                return true;
        seen[nseen] = t->tag;
        for (int i = 0; i < t->tag->nfields; i++)
            if (!restrictable1(t->tag->fields[i].type, seen, nseen + 1))
                return false;
        return true;
    default:                            /* void, Mutex, Condvar, Thread, a function */
        return false;
    }
}

bool type_restrictable(const struct type *t)
{
    const struct tagdef *seen[64];
    return restrictable1(t, seen, 0);
}
