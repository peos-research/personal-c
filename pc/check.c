/* The first check (pc.h): the type of every expression in Personal C, the
 * rules that need no control flow, and the edits that lower expressions:
 *
 *   unsafe       raw pointers (*, ->, [], arithmetic), casts to pointers,
 *                union reads, asm, calls of C functions not declared
 *                `safe` (PERSONALC.md 4.1)
 *   conversions  owned values are moved (move(x)), never copied; a borrow
 *                comes from an owned value, a borrow, &x or an array; an
 *                optional is not used where NULL is not allowed (flow.c
 *                checks the variables compared with NULL) (4.2-4.5)
 *   slices       s[i] checked, len, subslice, slice parameters as two (4.4)
 *   owned        released at the end of the scope (cleanup), released
 *                before a new value is assigned, moved by return (4.2)
 *   goto         not into the scope of an owned variable (4.2)
 *   atomics      Atomic<T> only through its built-ins, lowered to the
 *                compiler's __atomic_*; no load and store of one in one
 *                expression (5.4)
 *   floats       a float or a double becomes an integer only where it is
 *                proven to fit, or through saturate() (4.9)
 *   locks        Mutex<T> only through lock(), its LockGuard<T> a borrow
 *                mut kept in a local variable and let go by a cleanup;
 *                Condvar through wait, signal and broadcast (5.3)
 *   threads      spawn() of a safe function named directly with a
 *                Sendable argument, join() (5.2)
 *   shared       share(), what a shared pointer points at read only, its
 *                last owner dropping it (4.6); what holds a lock or an
 *                atomic never copied as bytes (5.3) */
#include "pc.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

static struct node *fn;         /* the function being checked */
static int ntemp;               /* pc_hN: hoisted slice arguments */
static struct type *t_int, *t_long, *t_size, *t_void, *t_char, *t_cchar;

/* for (i = 0; i < len(s); i++) with neither changed in the body: s[i] needs
 * no check; for (i = 0; i < N; i++), N a constant, with i not changed:
 * a[i] of an array of at least N needs none (s NULL, n N) */
struct proven { struct sym *i, *s; long n; };
static struct proven proven[64];
static int nproven;

/* owned locals and parameters of fn, for the goto rule */
static struct sym **owned_vars;
static int nowned;
/* the other locals of fn: goto and case do not jump past one's declaration
 * to where it is used (local_uses) */
static struct sym **plain_vars;
static int nplain;

/* s added to a list of any length (a limit would leave the rest unchecked) */
static void sym_add(struct sym ***list, int *n, struct sym *s)
{
    if (!(*n & (*n - 1)))           /* full: 0, 1, 2, 4, 8, ... */
        *list = realloc(*list, (size_t)(*n ? 2 * *n : 1) * sizeof **list);
    (*list)[(*n)++] = s;
}

static struct type *expr1(struct node *e);
static void stmt1(struct node *s);
static bool convert1(struct type *to, struct node *e, int mode, const char *what);
static bool func_match(const struct type *to, const struct type *from);
static void fixed_arg(struct type *to, struct node *e, const char *what, bool null);
static void cstr_arg(struct node *e, const char *what, bool null);
static bool value_match(const struct type *a, const struct type *b);
static int c_callback_mismatch(const struct type *f, const struct type *c);
static void cond1(struct node *e);
static bool slice_mut(const struct type *t);
static void init_sync(const struct type *t, struct node *in, bool top);
static void init_owned(const struct type *t, struct node *in, const char *what);
static bool init_checked(const struct type *t);
static void init_floats(const struct type *t, struct node *in, const char *what);
static bool in_braces(const struct type *t, const struct node *in);
static bool has_func_ptr(const struct type *t);
static bool narrow_int(const struct type *t);
static void float_int(const struct type *to, struct node *e, const char *what);
static bool is_float(const struct type *t);
static const struct type *wider_float(const struct type *a, const struct type *b);

/* Each edit belongs to a node (edit_of, edit_ol), so a copy of a node's
 * tokens (a piece_range) carries its own lowering and not its parent's:
 * expr's edits belong to the expression, convert's and cond's to the
 * context around it. */
static struct type *expr(struct node *e)
{
    int of = edit_of, ol = edit_ol;
    if (e) {
        edit_of = e->first;
        edit_ol = e->last;
    }
    struct type *t = expr1(e);
    edit_of = of;
    edit_ol = ol;
    return t;
}

static void stmt(struct node *s)
{
    int of = edit_of, ol = edit_ol;
    if (s) {
        edit_of = s->first;
        edit_ol = s->last;
    }
    stmt1(s);
    edit_of = of;
    edit_ol = ol;
}

static bool convert(struct type *to, struct node *e, int mode, const char *what)
{
    int of = edit_of, ol = edit_ol;
    edit_of = e->pf - 1;
    edit_ol = e->pl + 1;
    bool r = convert1(to, e, mode, what);
    edit_of = of;
    edit_ol = ol;
    return r;
}

static void cond(struct node *e)
{
    int of = edit_of, ol = edit_ol;
    edit_of = e->pf - 1;
    edit_ol = e->pl + 1;
    cond1(e);
    edit_of = of;
    edit_ol = ol;
}

static struct node *unparen(struct node *e)
{
    return e;
}

bool is_null_const(const struct node *e)
{
    if (!e)
        return false;
    if (e->kind == N_NUM)
        return strcmp(toks[e->first].text, "0") == 0 ||
               (e->first < e->last && toks[e->first].text[0] == '(');
    if (e->kind == N_IDENT && e->name && !strcmp(e->name, "nullptr"))
        return true;
    if (e->kind == N_CAST && e->type->kind == TY_PTR && e->type->base->kind == TY_VOID)
        return is_null_const(e->a);
    return false;
}

static bool is_local_var(const struct node *e)
{
    return e && e->kind == N_IDENT && e->sym && e->sym->kind == S_VAR && !e->sym->global &&
           !e->sym->is_static;
}

/* a borrowed slice parameter of a definition: no variable of its own, its
 * two parameters pc_p_NAME and pc_n_NAME (parse.c lower_params_def) */
static bool split_param(const struct node *e)
{
    return e && e->kind == N_IDENT && e->sym && e->sym->is_param && e->sym->type &&
           e->sym->type->kind == TY_SLICE && e->sym->type->own != OWN_OWNED;
}

/* a slice's pointer and length as C text pieces: the parameters of a split
 * one, else (s).ptr and (s).len of its tokens */
static struct piece *slice_part(const struct node *s, const char *part)
{
    if (split_param(s))
        return piece_text(fmt("pc_%c_%s", part[0] == 'p' ? 'p' : 'n', s->name));
    return pieces(piece_text("("), piece_range(s->pf, s->pl), piece_text(fmt(").%s", part)), NULL);
}

/* inside sizeof or _Alignof: nothing is read or written */
static int unevaluated;

/* a value nothing may write: const, or an array of such */
static bool never_written(const struct type *t)
{
    if (!t)
        return false;
    if (t->kind == TY_ARRAY)
        return never_written(t->base);
    return t->is_const;
}

/* a slice's or an array's pointer or length as C text pieces (an array:
 * itself, PC_COUNT of it) */
static struct piece *whole_part(const struct node *s, bool arr, const char *part)
{
    if (!arr)
        return slice_part(s, part);
    return pieces(piece_text(part[0] == 'l' ? "PC_COUNT(" : "("), piece_range(s->pf, s->pl), piece_text(")"), NULL);
}

static int roots_add(struct sym **out, int n, int max, struct sym *s)
{
    for (int i = 0; i < n; i++)
        if (out[i] == s)
            return n;
    if (n < max)
        out[n++] = s;
    return n;
}

/* the local variables a value may come from, each once: through `&`, `.`,
 * an index, subslice, `->` and `*` of owned and borrowed pointers, a lock's
 * Mutex, a call's one borrowed argument, both arms of ?: (NULL lends
 * nothing) and a comma's value. *none: one way it comes from none (a
 * global, a raw pointer, a call). globals: a global or a static local
 * reached without a pointer counts too (g, g.f, g[i], subslice(g, ...)), as
 * for lending to a call */
static int roots(const struct node *e, struct sym **out, int n, int max, bool *none, bool globals, bool via_ptr)
{
    switch (e->kind) {
    case N_IDENT:
        if (is_local_var(e))
            return roots_add(out, n, max, e->sym);
        if (globals && !via_ptr && e->sym && e->sym->kind == S_VAR)
            return roots_add(out, n, max, e->sym);
        break;
    case N_UNARY:
        if (!strcmp(e->op, "&"))
            return roots(e->a, out, n, max, none, globals, via_ptr);
        /* *p of an owned or borrowed pointer, as p-> below */
        if (!strcmp(e->op, "*") && e->a->type && e->a->type->kind == TY_PTR && e->a->type->own != OWN_NONE)
            return roots(e->a, out, n, max, none, globals, true);
        break;
    case N_MEMBER:
        if (!strcmp(e->op, "."))
            return roots(e->a, out, n, max, none, globals, via_ptr);
        /* through an owned or borrowed pointer: what it points into is the variable's */
        if (e->a->type && e->a->type->kind == TY_PTR && e->a->type->own != OWN_NONE)
            return roots(e->a, out, n, max, none, globals, true);
        break;
    case N_INDEX:
    case N_SUBSLICE:
        return roots(e->a, out, n, max, none, globals, via_ptr);
    case N_SYNC:
        /* a LockGuard borrows what its Mutex is in */
        if (e->name == K_lock && e->nlist == 1)
            return roots(e->list[0], out, n, max, none, false, via_ptr);
        break;
    case N_CALL: {
        /* a function with one borrowed parameter returns a borrow of it (4.3) */
        struct type *f = e->a->type ? type_func_of(e->a->type) : NULL;
        if (!f || (!type_is_borrow(f->base) && !type_borrows(f->base)))
            break;
        int k = -1, nb = 0;
        for (int i = 0; i < f->nparams; i++)
            if (type_is_borrow(f->params[i].type)) {
                k = i;
                nb++;
            }
        if (nb == 1 && k < e->nlist)
            return roots(e->list[k], out, n, max, none, false, via_ptr);
        break;
    }
    case N_COND: {
        /* either arm's (the value is one of them) */
        const struct node *arm[2] = { e->b ? e->b : e->a, e->c };
        for (int i = 0; i < 2; i++)
            if (!is_null_const(arm[i]))
                n = roots(arm[i], out, n, max, none, globals, via_ptr);
        return n;
    }
    case N_COMMA:
        return roots(e->b, out, n, max, none, globals, via_ptr);
    case N_ASSIGN:              /* p = v: what p holds now */
        return roots(e->a, out, n, max, none, globals, via_ptr);
    case N_GENERIC:
        for (int i = 0; i < e->nlist; i++)
            if (!is_null_const(e->list[i]))
                n = roots(e->list[i], out, n, max, none, globals, via_ptr);
        return n;
    }
    *none = true;
    return n;
}

/* the one local variable a value comes from, or NULL (none, or one of
 * several: ?: of two) */
struct sym *expr_root(const struct node *e)
{
    struct sym *r[2];
    bool none = false;
    int n = roots(e, r, 0, 2, &none, false, false);
    return n == 1 && !none ? r[0] : NULL;
}

/* every root, however many: one left out would be a borrow nobody follows */
static struct sym **roots_all(const struct node *e, bool globals, int *n)
{
    for (int max = 8;; max *= 2) {
        struct sym **out = xalloc((size_t)max * sizeof *out);
        bool none = false;
        *n = roots(e, out, 0, max, &none, globals, false);
        if (*n < max)
            return out;
    }
}

/* every local variable a value may come from (both arms of ?:): n of them */
struct sym **expr_roots(const struct node *e, int *n)
{
    return roots_all(e, false, n);
}

/* the values an initializer of a borrowing struct lends to its borrow
 * fields (4.3), at any depth: the elements convert() marked lent. lent1
 * with out NULL counts them */
static int lent1(const struct node *e, const struct node **out, int n)
{
    if (e->kind == N_COMPLIT)
        return lent1(e->a, out, n);
    if (e->kind == N_INIT) {
        for (int i = 0; i < e->nlist; i++)
            n = lent1(e->list[i], out, n);
        return n;
    }
    if (e->lent && out)
        out[n] = e;
    return n + e->lent;
}

const struct node **init_lent(const struct node *e, int *n)
{
    const struct node **out = xalloc((size_t)(lent1(e, NULL, 0) + 1) * sizeof *out);
    *n = lent1(e, out, 0);
    return out;
}

/* the variables a value lent to a call comes from, for the rule that one
 * value is not lent twice to one call when once is borrow mut (4.3):
 * expr_roots', and a global or a static local (g, g.f, g[i], subslice(g,
 * ...)), which expr_root leaves out; both arms of ?:. n of them */
struct sym **lend_roots(const struct node *e, int *n)
{
    return roots_all(e, true, n);
}

/* where a borrow's value comes from in the end: through the local borrow
 * variables it was taken from, to a parameter or a local */
static struct sym *borrow_origin(const struct node *e)
{
    struct sym *r = expr_root(e);
    for (int i = 0; r && r->borrows_from && i < 64; i++)
        r = r->borrows_from;
    return r;
}

/* the one variable every borrow an initializer gives comes from in the
 * end, or NULL (none, or several) */
static struct sym *init_origin(const struct node *in)
{
    int n;
    const struct node **lent = init_lent(in, &n);
    struct sym *r = NULL;
    for (int i = 0; i < n; i++) {
        struct sym *o = borrow_origin(lent[i]);
        if (!o || (r && o != r))
            return NULL;
        r = o;
    }
    return r;
}

/* moved and released: an owned pointer or slice, a struct with owned fields */
static bool is_owned(const struct type *t)
{
    return type_owns(t);
}

/* e's value is only looked at or thrown away: an owned one made right there (a
 * call, an allocation, a move) would never be released */
static const struct node *stmtexpr_value;   /* the last statement of the ({ }) around: its value is used */
static void unkept(const struct node *e)
{
    if (!e || !e->type)
        return;
    switch (e->kind) {
    case N_COND:
        unkept(e->b);
        unkept(e->c);
        return;
    case N_COMMA:
        unkept(e->b);
        return;
    case N_CAST:
        unkept(e->a);
        return;
    case N_CALL:
    case N_ALLOC:
    case N_ALLOC_SLICE:
    case N_SPAWN:
    case N_SHARE:
    case N_MOVE:
    case N_COMPLIT:
        break;
    default:
        return;
    }
    if (!e->pc || !is_owned(e->type))
        return;
    bool shared = e->type->kind == TY_PTR && e->type->own == OWN_SHARED;
    error_node(e, "the %s this makes is never released", shared ? "owner" : "owned value");
    diag_label("made here and never stored");
    diag_help("store it in %s variable; it is released when that variable's scope ends", shared ? "a shared" : "an owned");
}

/* the same for what is reached through e: one that may be NULL is refused for that */
static void unkept_owner(const struct node *e)
{
    if (e->type && !e->type->optional)
        unkept(e);
}

/* what releases a value of t (its address given); its drop function emitted */
static const char *release_fn(const struct type *t)
{
    if (t->kind == TY_SLICE)
        slice_use(t, fn ? fn->first : 0);
    else if (t->kind == TY_PTR && type_drops(t->base))
        drop_use(t->base, fn ? fn->first : 0);
    else if (t->kind == TY_STRUCT || t->kind == TY_MUTEX || t->kind == TY_ARRAY)
        drop_use(t, fn ? fn->first : 0);
    if (t->kind == TY_PTR && t->own == OWN_SHARED)
        sync_use();                 /* pc_share_release */
    return release_name(t);
}

/* a place: a field of a local variable, reached by `.` and `->` through
 * owned and borrowed pointers (not raw ones); flow.c follows its NULL */
bool is_place(const struct node *e)
{
    if (!e || e->kind != N_MEMBER)
        return false;
    const struct node *a = e->a;
    bool deref = !strcmp(e->op, ".") && a->kind == N_UNARY && !strcmp(a->op, "*");     /* (*p).f is p->f */
    if (deref)
        a = a->a;
    if (!is_local_var(a) && !is_place(a))
        return false;
    if (!strcmp(e->op, ".") && !deref)
        return true;
    return a->type && a->type->kind == TY_PTR && a->type->own != OWN_NONE;
}

/* where an owned value is stored and its old value released first: a local
 * variable or a parameter, and what is reached from one, or from a call's
 * borrow, by `.`, by `->` and `*` through owned and borrowed pointers, and
 * by an index of a slice or an array; not through a raw pointer, a global
 * or a value no variable holds */
static bool owned_place(const struct node *e)
{
    const struct type *a = e->a ? e->a->type : NULL;
    switch (e->kind) {
    case N_IDENT:
        return is_local_var(e);
    case N_CALL:
        return type_is_borrow(e->type);
    case N_MEMBER:
        if (!strcmp(e->op, "."))
            return owned_place(e->a);
        return a && a->kind == TY_PTR && a->own != OWN_NONE && owned_place(e->a);
    case N_UNARY:
        return !strcmp(e->op, "*") && a && a->kind == TY_PTR && a->own != OWN_NONE && owned_place(e->a);
    case N_INDEX:
        return a && (a->kind == TY_SLICE || a->kind == TY_ARRAY) && owned_place(e->a);
    }
    return false;
}

/* a place reached through a raw pointer or from a global or a static:
 * refused outside unsafe { } on its own (need_unsafe, 4.1) */
static bool through_raw(const struct node *e)
{
    for (; e; e = e->a) {
        const struct type *a = e->a ? e->a->type : NULL;
        if (e->kind == N_IDENT)
            return e->sym && (e->sym->global || e->sym->is_static);
        if (e->kind != N_MEMBER && e->kind != N_UNARY && e->kind != N_INDEX)
            return false;
        if ((e->kind != N_MEMBER || strcmp(e->op, ".")) && a && a->kind == TY_PTR && a->own == OWN_NONE)
            return true;
    }
    return false;
}

/* an Option field or element owned_place reaches: moved out and released,
 * left NULL */
static bool option_place(const struct node *e)
{
    return (e->kind == N_MEMBER || e->kind == N_INDEX) && e->type && e->type->optional && owned_place(e);
}

/* a part of t that owns something, as a message names it ("field 'common'
 * (shared Option<struct c *>)"), or NULL when t itself is owned */
static const char *owner_part(const struct type *t)
{
    if (!t || t->kind != TY_STRUCT || !t->tag)
        return NULL;
    for (int i = 0; i < t->tag->nfields; i++) {
        struct field *f = &t->tag->fields[i];
        if (f->name && type_owns(f->type))
            return fmt("field '%s' (%s)", f->name, type_pc(f->type));
    }
    return NULL;
}

/* the borrow, read-only slice or shared pointer through which the place e
 * is reached read only, or NULL; what an owned field of what it points at
 * owns is read only too (b->buf[i], s->p->v), as with Rust's &Box<T> */
static const struct node *read_only_via(const struct node *e)
{
    const struct node *p;
    if (!e)
        return NULL;
    if (e->kind == N_MEMBER && !strcmp(e->op, "."))
        return read_only_via(e->a);
    if (e->kind == N_MEMBER || e->kind == N_INDEX || e->kind == N_SUBSLICE ||
        (e->kind == N_UNARY && !strcmp(e->op, "*")))
        p = e->a;
    else
        return NULL;
    const struct type *t = p->type;
    if (!t)
        return NULL;
    if (t->kind == TY_ARRAY)
        return read_only_via(p);    /* an array is part of what holds it */
    if (t->kind == TY_PTR && (t->own == OWN_BORROW || t->own == OWN_SHARED))
        return p;
    if (t->kind == TY_SLICE && !slice_mut(t))
        return p;
    if ((t->kind == TY_PTR || t->kind == TY_SLICE) && t->own == OWN_OWNED)
        return read_only_via(p);
    /* a borrow mut reached through what may only be read is read only
     * too (a borrowing struct's field through a borrow, Rust's & &mut) */
    if ((t->kind == TY_PTR || t->kind == TY_SLICE) && t->own == OWN_BORROW_MUT)
        return read_only_via(p);
    return NULL;
}

/* t made read only: a field or an element reached through one */
static struct type *read_only(struct type *t)
{
    if (!t || t->is_const)
        return t;
    t = type_copy(t);
    t->is_const = true;
    return t;
}

/* an expression that may be read twice: no calls, no ++ or --, no
 * assignments, no volatile and no index of its own (each with a check) */
static bool pure(const struct node *e)
{
    if (!e)
        return true;
    if (e->type && e->type->is_volatile)
        return false;
    switch (e->kind) {
    case N_IDENT:
        return e->sym && e->sym->kind != S_FUNC;
    case N_NUM:
    case N_CHAR:
    case N_SIZEOF:
    case N_ALIGNOF:
        return true;
    case N_MEMBER:
    case N_CAST:
        return pure(e->a);
    case N_UNARY:
        return strcmp(e->op, "&") && pure(e->a);
    case N_BINARY:
        return pure(e->a) && pure(e->b);
    case N_COND:
        return pure(e->a) && pure(e->b) && pure(e->c);
    }
    return false;
}

/* a place as written, for messages: l->head.next */
const char *place_text(const struct node *e)
{
    if (e->kind == N_IDENT)
        return e->name;
    if (e->kind == N_MEMBER)
        return fmt("%s%s%s", place_text(e->a), e->op, e->name);
    if (e->kind == N_UNARY)
        return fmt("(*%s)", place_text(e->a));
    return "?";
}

/* what: the thing done; why: what is not checked about it; fix: what to
 * do instead (NULL: do it in unsafe { }) */
static bool need_unsafe(const struct node *e, const char *what, const char *why, const char *fix)
{
    if (e->in_unsafe || !e->pc)
        return true;
    error_node(e, "%s outside unsafe { }", what);
    diag_label("%s", why ? why : "Personal C cannot check this");
    diag_help("%s", fix ? fix : "do it inside unsafe { }, once you have checked it by hand");
    return false;
}

/* a value whose type is not worked out (typeof of an expression, _Atomic(T),
 * __auto_type, a _Generic of several types: TY_UNKNOWN with a spelling; one
 * without was refused already), used where the type says what is checked */
static bool unfollowed(const struct node *e, const char *use)
{
    const struct type *t = e->type;
    if (!t || t->kind != TY_UNKNOWN || (!t->spelling && pc_errors) || !e->pc || e->in_unsafe)
        return false;
    error_node(e, "'%s' is %s, and its type is not worked out", expr_text(e), use);
    if (t->spelling)
        diag_label("its type is %s", t->spelling);
    diag_help("declare it with its type written out");
    return true;
}

/* the value a borrow e comes from that lasts only to the end of the full
 * expression: a struct a call returns (or ?:, a comma or an assignment
 * gives), of which an array or an element is lent; NULL: none */
static const struct node *temporary(const struct node *e);

/* the same for the place e itself, whose address is taken */
static const struct node *temporary_place(const struct node *e)
{
    const struct type *a = e->a ? e->a->type : NULL;
    if (e->kind == N_IDENT || e->kind == N_STR || e->kind == N_COMPLIT)
        return NULL;
    if (e->kind == N_MEMBER && !strcmp(e->op, "."))
        return temporary_place(e->a);
    if (e->kind == N_INDEX && a && a->kind == TY_ARRAY)
        return temporary_place(e->a);
    if (e->kind == N_MEMBER || e->kind == N_INDEX || e->kind == N_UNARY)
        return temporary(e->a);
    return e;
}

static const struct node *temporary(const struct node *e)
{
    const struct node *t = NULL;
    struct type *f = e->kind == N_CALL ? type_func_of(e->a->type) : NULL;
    if (e->type && e->type->kind == TY_ARRAY)
        return temporary_place(e);
    if (e->kind == N_SUBSLICE)
        return temporary(e->a);
    if (e->kind == N_UNARY && !strcmp(e->op, "&"))
        return temporary_place(e->a);
    if (e->kind == N_MEMBER && !strcmp(e->op, ".") && type_is_borrow(e->type))
        return temporary(e->a);             /* a borrow a struct made here holds */
    if (e->kind == N_COND || e->kind == N_COMMA)
        t = e->b ? temporary(e->b) : NULL;
    if (e->kind == N_COND && !t)
        t = temporary(e->c);
    for (int i = 0; e->kind == N_GENERIC && !t && i < e->nlist; i++)
        t = temporary(e->list[i]);
    /* a borrow a call returns, or a struct of them, is of its borrowed parameter (4.3) */
    for (int i = 0; f && (type_is_borrow(f->base) || type_borrows(f->base)) && !t && i < f->nparams && i < e->nlist; i++)
        t = type_is_borrow(f->params[i].type) ? temporary(e->list[i]) : NULL;
    return t;
}

/* a borrow kept in a variable or a field (CV_VALUE), of a value that is gone
 * at the end of its declaration */
static const struct node *ended;     /* the value last said to end: said once */
static bool of_temporary(const struct node *e, const char *what)
{
    const struct node *t = e->pc && !e->in_unsafe ? temporary(e) : NULL;
    if (!t || t == ended)
        return t != NULL;
    ended = t;
    error_node(e, "%s would borrow a value that ends with this expression", what);
    diag_label("'%s' is kept nowhere", expr_text(t));
    diag_help("store it in a variable first, and borrow that");
    return true;
}

/* a use that needs the value non-NULL: flow.c checks a variable; anything
 * else that may be NULL is refused here */
static void need_nonnull(struct node *e)
{
    if (!e->type || !e->type->optional)
        return;
    if (e->kind == N_MOVE && (is_local_var(e->a) || is_place(e->a))) {
        e->a->need_nonnull = true;
        return;
    }
    if (is_local_var(e) || is_place(e)) {
        e->need_nonnull = true;
        return;
    }
    error_node(e, "this %s may be NULL", type_pc(e->type));
    diag_label("used without a NULL check");
    const struct node *x = e->kind == N_MOVE ? e->a : e;
    if (x->kind == N_INDEX || (x->kind == N_MEMBER && !is_place(x))) {
        /* an element (or a field of one) is not followed from one use to the next */
        struct type *b = type_copy(x->type);
        b->own = type_is_thread(b) ? OWN_OWNED : OWN_BORROW;
        diag_note("pecc follows comparisons with NULL of variables and of their fields, not of %s",
                  x->kind == N_INDEX ? "an element" : "this field");
        if (type_is_thread(b))
            diag_help("move it into a variable and compare that: owned Option<Thread *> t = move(%s); "
                      "if (t != NULL) ... join(t)", expr_text(x));
        else
            diag_help("lend it to a variable and compare that: %s v = %s; if (v != NULL) ...; or "
                      "move() it into an owned one", type_pc(b), expr_text(x));
        return;
    }
    diag_help("store it in a variable and compare it with NULL before using it");
}

/* where the owned value e comes from: a move, a call, an allocation */
static bool owned_source(struct node *e, const char *to)
{
    e = unparen(e);
    switch (e->kind) {
    case N_MOVE:
    case N_CALL:
    case N_ALLOC:
    case N_ALLOC_SLICE:
    case N_SPAWN:
    case N_SHARE:
    case N_INIT:            /* a struct with owned fields, made: { ... }, (struct s){ ... } */
    case N_COMPLIT:
        return true;
    case N_COND:                /* (NULL in an arm owns nothing) */
        return (!e->b || is_null_const(e->b) || owned_source(e->b, to)) && (is_null_const(e->c) || owned_source(e->c, to));
    case N_COMMA:
        return owned_source(e->b, to);
    case N_INDEX:           /* an element: moved out as a field is, a struct one never */
    case N_IDENT:
    case N_MEMBER: {
        if (e->kind == N_INDEX && (!e->type || e->type->kind == TY_STRUCT))
            break;
        const char *p = e->kind == N_INDEX ? expr_text(e) : place_text(e);
        if (e->type && e->type->kind == TY_PTR && e->type->own == OWN_SHARED) {
            error_node(e, "'%s' is shared: giving it to %s needs move(%s) or share(%s)", p, to, p, p);
            diag_label("copying it would make an owner the count does not know");
            diag_help("write move(%s) to give this owner away, or share(%s) to make one more; to lend "
                      "it instead, make the receiver a borrow", p, p);
            return false;
        }
        error_node(e, "'%s' is owned: giving it to %s needs move(%s)", p, to, p);
        diag_label("copying it would make two owners");
        if (e->kind != N_IDENT && e->type && !e->type->optional)
            diag_note("only an Option<owned ...> field or element is moved out (it is left NULL)");
        diag_help("write move(%s) to give it away; to lend it instead, make the receiver a borrow", p);
        return false;
    }
    }
    if (e->type && e->type->kind == TY_STRUCT) {
        error_node(e, "%s has owned fields: it is moved, not copied", type_pc(e->type));
        diag_label("a copy of it would make two owners of its fields");
        if (owner_part(e->type))
            diag_note("it owns its %s", owner_part(e->type));
        diag_help("move() it: move() takes a local variable, or an Option field or element; or build the new "
                  "value with { ... }, its owned parts given by move()");
    } else {
        error_node(e, "an owned value comes from move(), a call or an allocation");
        diag_label("not one of them");
    }
    return false;
}

/* a whole value read of what holds a Mutex, a Condvar or an atomic (an
 * initializer, an assignment, an argument, a return value, an element of
 * { }): its bytes would be read without the lock or the built-ins while
 * other threads use them, and a lock this thread holds would be copied
 * held (5.3). A move (of a local), a call's value and a value made of { }
 * are not copies; a struct with owned fields is refused as a copy anyway. */
static void sync_copy(const struct node *e)
{
    const struct type *t = e->type;
    if (!e->pc || !t || (t->kind != TY_STRUCT && t->kind != TY_UNION) || type_drops(t) ||
        e->kind == N_MOVE || e->kind == N_CALL || e->kind == N_INIT || e->kind == N_COMPLIT)
        return;
    const char *held = type_sync_held(t);
    if (!held)
        return;
    bool atomic = held[3] == 'a';
    error_node(e, "a copy of %s, which holds %s", type_pc(type_unqual(t)), held);
    diag_label("read here as bytes, %s", atomic ? "not through the built-ins" : "without its lock");
    diag_note("%s", atomic ? "another thread may be changing it meanwhile"
                           : "another thread may be using it meanwhile, or this one may hold its lock");
    diag_help("%s, or move() it", atomic ? "load() its atomics and copy the other fields one by one"
                                         : "lock it and copy the fields");
}

static bool elem_ok(const struct type *to, const struct type *from, const struct node *e)
{
    if (!type_same(to->base, from->base) || !type_words(to->base, from->base, to->own == OWN_BORROW)) {
        error_node(e, "expected %s, found %s", type_pc(to), type_pc(from));
        diag_label("this is %s", type_pc(from));
        return false;
    }
    return true;
}

static bool slice_mut(const struct type *t)
{
    return t->own == OWN_OWNED || t->own == OWN_BORROW_MUT;
}

enum { CV_VALUE, CV_ARG };

/* e (typed) used as a `to`: checked, and lowered. CV_ARG: a slice
 * parameter, two arguments (ptr, len); the call hoists what it cannot
 * name twice (returns true then) */
static bool convert1(struct type *to, struct node *e, int mode, const char *what)
{
    struct type *from = e->type;
    if (!to || !from)
        return false;
    float_int(to, e, what);
    if (to->kind == TY_UNKNOWN && !from->guard) {
        /* a variable whose type is not worked out (typeof of an expression, __auto_type) releases nothing */
        unkept(e);
        return false;
    }
    if (from->kind == TY_UNKNOWN) {
        if ((to->kind == TY_PTR && (to->own != OWN_NONE || to->fixed > 0 || mode == CV_ARG || type_is_func_ptr(to))) ||
            to->kind == TY_SLICE || to->kind == TY_MUTEX || type_owns(to) || type_borrows(to))
            unfollowed(e, fmt("given to %s, %s", what, type_pc(to)));
        return false;
    }
    bool null = is_null_const(e);
    sync_copy(e);

    /* a LockGuard comes from lock(), and is lent (as a borrow), never
     * moved, copied or stored (5.3) */
    if (to->guard) {
        if (e->kind == N_MOVE && from->guard)
            return false;               /* refused as a move already */
        if (e->kind != N_SYNC || e->name != K_lock) {
            error_node(e, "a LockGuard is made only by lock()");
            diag_label("this is %s", type_pc(from));
            diag_help("%s", from->guard ? "lend the guard instead: a borrow mut T * variable takes it as it is"
                                        : "LockGuard<T> g = lock(m);");
        } else if (!type_same(to->base, from->base)) {
            error_node(e, "expected %s, found %s", type_pc(to), type_pc(from));
            diag_label("this locks %s", type_pc(from->base));
        }
        return false;
    }
    if (from->guard && !(to->kind == TY_PTR && (to->own == OWN_BORROW || to->own == OWN_BORROW_MUT)) &&
        !(to->kind == TY_PTR && to->own == OWN_NONE && e->in_unsafe) && e->pc) {
        error_node(e, "a LockGuard is not moved, copied or stored");
        diag_label("given to %s, %s", what, type_pc(to));
        diag_help("lend it to a borrow (borrow mut %s *); the lock is held while the guard lasts",
                  type_pc(from->base));
        return false;
    }
    if ((to->kind == TY_MUTEX || to->kind == TY_COND) && from->kind != to->kind && e->pc) {
        error_node(e, "%s needs %s", what, type_pc(to));
        diag_label("this is %s", type_pc(from));
        return false;
    }

    if (to->kind == TY_STRUCT && type_borrows_mut(to) && e->pc && !e->in_unsafe) {
        /* a borrow mut copied would be two ways to change one value (4.3) */
        const struct node *u = unparen(e);
        if (u->kind == N_IDENT || u->kind == N_MEMBER || u->kind == N_INDEX ||
            (u->kind == N_UNARY && !strcmp(u->op, "*"))) {
            error_node(e, "%s holds a borrow mut, and is not copied", type_pc(to));
            diag_label("a copy of %s", expr_text(e));
            diag_help("lend it instead (borrow mut %s *), or make another one", type_pc(to));
            return false;
        }
    }
    if (to->kind == TY_STRUCT && type_borrows(to)) {
        /* a struct of borrows kept: what it borrows is borrowed as long as it is */
        if (mode == CV_VALUE)
            of_temporary(e, what);
        e->borrow_mut_use = type_borrows_mut(to), e->lent = true;
    }
    if (to->kind == TY_STRUCT && type_drops(to)) {
        /* a struct with owned fields: moved, never copied (4.2) */
        if (e->kind != N_INIT)
            owned_source(e, what);
        return false;
    }

    if (to->kind == TY_SLICE) {
        const char *name = slice_name(to);
        slice_use(to, fn ? fn->first : e->first);
        if (null) {
            if (!to->optional) {
                error_node(e, "NULL where %s may not be NULL", type_pc(to));
                diag_label("NULL here");
                diag_help("make the target Option<%s> if it may be NULL", type_pc(to));
            }
            edit_skip(e->pf, e->pl, mode == CV_ARG ? "0, 0" : fmt("(%s){0}", name));
            return false;
        }
        if (from->kind == TY_SLICE) {
            if (to->own == OWN_OWNED) {
                if (from->own != OWN_OWNED) {
                    error_at(&toks[e->pf], "%s needs an owned slice", what);
                    diag_span(&toks[e->pl]);
                    diag_label("this is %s", type_pc(from));
                    return false;
                }
                owned_source(e, what);
            } else if (to->own == OWN_BORROW_MUT && (!slice_mut(from) || read_only_via(e))) {
                error_at(&toks[e->pf], "%s needs a borrow mut slice", what);
                diag_span(&toks[e->pl]);
                if (slice_mut(from))
                    diag_label("reached through %s, which may only be read", type_pc(read_only_via(e)->type));
                else
                    diag_label("%s may only be read", type_pc(from));
            } else if (from->own == OWN_OWNED && (e->kind == N_CALL || e->kind == N_ALLOC_SLICE)) {
                error_at(&toks[e->pf], "the owned slice this makes is never released");
                diag_span(&toks[e->pl]);
                diag_label("made here and never stored");
                diag_help("store it in an owned variable first; it is released when that "
                          "variable's scope ends");
            }
            elem_ok(to, from, e);
            if (from->optional && !to->optional)
                need_nonnull(e);
            if (to->own != OWN_OWNED && mode == CV_VALUE)
                of_temporary(e, what);
            if (to->own == OWN_BORROW_MUT || to->own == OWN_BORROW)
                e->borrow_mut_use = to->own == OWN_BORROW_MUT, e->lent = true;
            if (mode == CV_ARG) {
                struct node *u = unparen(e);
                if (split_param(u)) {               /* passed on as its two parameters */
                    edit_skip(e->pf, e->pl, fmt("pc_p_%s, pc_n_%s", u->name, u->name));
                    return false;
                }
                if (u->kind == N_IDENT || (u->kind == N_MEMBER && is_local_var(u->a))) {
                    edit_post(e->pl, ".ptr, ");
                    edit_post_range(e->pl, e->pf, e->pl);
                    edit_post(e->pl, ".len");
                    return false;
                }
                return true;
            }
            if (strcmp(slice_name(from), name)) {
                edit_pre(e->pf, fmt("PC_CV(%s, ", name));
                edit_post(e->pl, ")");
            }
            return false;
        }
        /* a string literal before arrays: a borrow, without its NUL */
        if (e->kind == N_STR) {
            if (to->own != OWN_BORROW || to->base->kind != TY_INT ||
                strcmp(to->base->spelling, "char")) {
                error_at(&toks[e->pf], "a string is a borrow Slice<const char>, not %s", type_pc(to));
                diag_label("a string's characters may not be changed");
                if (to->own == OWN_BORROW_MUT)
                    diag_help("to change them, copy the string into an array first: "
                              "char s[] = \"...\";");
                return false;
            }
            e->lent = true;
            if (mode == CV_ARG) {
                edit_post(e->pl, ", sizeof(");
                edit_post_range(e->pl, e->pf, e->pl);
                edit_post(e->pl, ") - 1");
            } else {
                edit_pre(e->pf, fmt("PC_STR(%s, ", name));
                edit_post(e->pl, ")");
            }
            return false;
        }
        if (from->kind == TY_ARRAY) {
            struct type *as = type_new(TY_SLICE);
            as->base = from->base;
            as->own = OWN_BORROW_MUT;
            if (to->own == OWN_OWNED) {
                error_at(&toks[e->pf], "%s needs an owned slice", what);
                diag_span(&toks[e->pl]);
                diag_label("an array is not owned: it is released with its scope");
                diag_help("allocate an owned one with alloc_slice(T, n)");
            }
            if (to->own == OWN_BORROW_MUT && from->base->is_const) {
                error_at(&toks[e->pf], "%s needs a borrow mut slice", what);
                diag_span(&toks[e->pl]);
                diag_label("the array is const");
            }
            elem_ok(to, as, e);
            if (mode == CV_VALUE)
                of_temporary(e, what);
            e->borrow_mut_use = to->own == OWN_BORROW_MUT, e->lent = true;
            if (mode == CV_ARG) {
                edit_post(e->pl, ", PC_COUNT(");
                edit_post_range(e->pl, e->pf, e->pl);
                edit_post(e->pl, ")");
            } else {
                edit_pre(e->pf, fmt("PC_ARR(%s, ", name));
                edit_post(e->pl, ")");
            }
            return false;
        }
        error_node(e, "%s needs %s", what, type_pc(to));
        diag_label("this is %s", type_pc(from));
        struct node *u = unparen(e);
        if (u->kind == N_COND && u->c && ((u->b && u->b->type && u->b->type->kind == TY_ARRAY) ||
                                          (u->c->type && u->c->type->kind == TY_ARRAY)))
            diag_help("?: makes a pointer of an array, as in C: make each arm a slice, "
                      "c ? subslice(a, 0, len(a)) : subslice(b, 0, len(b)), or use if and else");
        return false;
    }

    if (to->kind == TY_PTR && to->fixed > 0) {
        fixed_arg(to, e, what, null);
        return false;
    }
    if (to->kind == TY_PTR && to->own == OWN_NONE && to->base && to->base->kind == TY_INT && to->base->is_const &&
        to->base->spelling && !strcmp(to->base->spelling, "char") && mode == CV_ARG && e->pc && !e->in_unsafe) {
        cstr_arg(e, what, null);
        return false;
    }
    if (to->kind == TY_PTR && to->own != OWN_NONE) {
        if (null) {
            if (!to->optional) {
                struct type *o = type_copy(to);
                o->optional = true;
                error_node(e, "NULL where %s may not be NULL", type_pc(to));
                diag_label("NULL here");
                diag_help("declare it %s if it may be NULL", type_pc(o));
            }
            return false;
        }
        if (from->kind == TY_SLICE) {
            error_node(e, "%s needs %s", what, type_pc(to));
            diag_label("this is %s", type_pc(from));
            return false;
        }
        if (from->kind != TY_PTR) {
            if (e->pc && !e->in_unsafe) {
                error_node(e, "%s needs %s", what, type_pc(to));
                if (from->kind == TY_ARRAY) {
                    diag_label("an array");
                    diag_help("an array is lent as a slice: make the receiver a Slice<...>");
                } else {
                    diag_label("this is %s", type_pc(from));
                }
            }
            return false;
        }
        /* released as a void *, what it owns would never be */
        bool drops = to->base->kind == TY_VOID && (to->own == OWN_OWNED || to->own == OWN_SHARED) &&
                     (type_drops(from->base) || type_is_thread(from));
        if (drops && e->pc && !e->in_unsafe) {
            error_node(e, "%s needs %s", what, type_pc(to));
            diag_label("this is %s, which owns more than its own memory", type_pc(from));
            diag_help("released as a void *, only that would be freed: keep its type");
            return false;
        }
        /* another type behind the pointer: C only warns (void on either side, not even that) */
        if (e->pc && !e->in_unsafe && from->own != OWN_NONE && to->base->kind != TY_VOID &&
            (!type_same(to->base, from->base) || (from->base->kind == TY_UNKNOWN && from->base->spelling) ||
             !type_words(to->base, from->base, to->own == OWN_BORROW || to->own == OWN_SHARED) ||
             type_has_vla(to->base))) {     /* (an array of a length not known: nor whether it is that long) */
            error_node(e, "%s needs %s", what, type_pc(to));
            diag_label("this is %s", type_pc(from));
            diag_help("what it points at would be read as another type");
            return false;
        }
        if (from->optional && !to->optional)
            need_nonnull(e);
        if (to->own == OWN_OWNED) {
            if (from->own != OWN_OWNED) {
                error_node(e, "%s needs an owned pointer", what);
                diag_label("this is %s", type_pc(from));
                return false;
            }
            owned_source(e, what);
            return false;
        }
        if (to->own == OWN_SHARED) {
            if (from->own != OWN_SHARED) {
                error_node(e, "%s needs a shared pointer", what);
                diag_label("this is %s", type_pc(from));
                if (from->own == OWN_OWNED)
                    diag_help("share(move(p)) makes an owned object shared");
                return false;
            }
            owned_source(e, what);
            return false;
        }
        /* a borrow */
        if ((from->own == OWN_OWNED || from->own == OWN_SHARED) &&
            (unparen(e)->kind == N_CALL || unparen(e)->kind == N_ALLOC || unparen(e)->kind == N_SPAWN ||
             unparen(e)->kind == N_SHARE || unparen(e)->kind == N_MOVE)) {
            error_node(e, "the owned value this makes is never released");
            diag_label("made here and never stored");
            diag_help("store it in an owned variable first; it is released when that "
                      "variable's scope ends");
        }
        if (from->own == OWN_NONE && e->pc && !e->in_unsafe) {
            error_node(e, "%s needs %s", what, type_pc(to));
            diag_label("a raw pointer is not a borrow");
            diag_help("lend it inside unsafe { }, once you know it is valid, or make it a borrow "
                      "where it comes from");
        } else if (to->own == OWN_BORROW_MUT && (from->own == OWN_BORROW || from->own == OWN_SHARED)) {
            error_node(e, "%s needs a borrow mut", what);
            diag_label("%s may only be read", type_pc(from));
            if (from->own == OWN_SHARED)
                diag_help("what a shared pointer points at is read only: change it through a Mutex<T> "
                          "or an Atomic<T> in it");
        } else if (to->own == OWN_BORROW_MUT && read_only_via(e)) {
            error_node(e, "%s needs a borrow mut", what);
            diag_label("reached through %s, which may only be read", type_pc(read_only_via(e)->type));
        } else if (mode == CV_VALUE) {
            of_temporary(e, what);
        }
        e->borrow_mut_use = to->own == OWN_BORROW_MUT, e->lent = true;
        return false;
    }

    if (to->kind == TY_PTR) {
        struct type *ff = type_func_of(from);
        if (ff && !ff->safe && !null && e->pc && !e->in_unsafe) {
            /* a pointer to a function not declared safe: whatever is given
             * it (a safe C function's callback) could call it unchecked */
            struct node *u = unparen(e);
            if (u->kind == N_UNARY && u->a)
                u = unparen(u->a);
            const char *n = u->kind == N_IDENT ? u->name : "a function";
            need_unsafe(e, fmt("taking %s as a value", n),
                        fmt("%s is plain C, not declared safe", n),
                        "do it inside unsafe { }, or declare the function in a .ph with `safe` "
                        "and a Personal C signature");
            return false;
        }
        struct type *tf = type_func_of(to);
        if (tf && !ff && !null && e->pc && !e->in_unsafe) {
            /* called, it would run what is no function: a number, an object's address */
            error_node(e, "%s needs %s", what, type_pc(to));
            diag_label("this is %s", type_pc(from));
            diag_help("give it a function of that type, or NULL");
            return false;
        }
        if (ff && tf && !tf->safe && ff->safe && !null && e->pc && !e->in_unsafe) {
            /* a safe function given to C (a server's table, 4.11): C calls it
             * with what its C type says, so lowered it takes exactly that,
             * and nothing it is given is its to release */
            int bad = c_callback_mismatch(tf, ff);
            if (bad) {
                error_node(e, "%s needs a function C calls as %s", what, type_pc(to));
                if (bad > 0)
                    diag_label("its parameter %d is %s, C passes %s", bad, type_pc(ff->params[bad - 1].type),
                               type_pc(tf->params[bad - 1].type));
                else
                    diag_label("this is %s", type_pc(from));
                diag_help("take each pointer as borrow (C's const T *) or borrow mut (C's T *), in C's order");
            }
            return false;
        }
        if (ff && tf && !null && e->pc && !e->in_unsafe && !type_func_match(tf, ff)) {
            /* a call through the pointer would pass what the function does
             * not take, or lend what it releases */
            error_node(e, "%s needs %s, found %s", what, type_pc(to), type_pc(from));
            int k = -1;
            for (int i = 0; i < tf->nparams && i < ff->nparams && k < 0; i++)
                if (!type_match(tf->params[i].type, ff->params[i].type))
                    k = i;
            if (tf->nparams == ff->nparams && k >= 0)
                diag_label("its parameter %d is %s, the pointer's %s", k + 1, type_pc(ff->params[k].type),
                           type_pc(tf->params[k].type));
            else if (tf->nparams == ff->nparams && tf->variadic == ff->variadic)
                diag_label("it returns %s, the pointer's function %s", type_pc(ff->base), type_pc(tf->base));
            else
                diag_label("a function of another type");
            diag_help("give it a function of exactly that type");
            return false;
        }
        if (from->kind == TY_SLICE) {
            error_node(e, "%s is a raw pointer, and this is a slice", what);
            diag_label("a slice");
            diag_help("a slice's pointer is its .ptr, used inside unsafe { }");
        } else if ((from->own == OWN_OWNED || from->own == OWN_SHARED) &&
                   (unparen(e)->kind == N_CALL || unparen(e)->kind == N_ALLOC || unparen(e)->kind == N_SPAWN ||
                    unparen(e)->kind == N_SHARE)) {
            error_node(e, "the owned value this makes is never released");
            diag_label("made here and never stored");
            diag_help("store it in an owned variable first; it is released when that "
                      "variable's scope ends");
        }
        return false;
    }
    if (is_owned(from) && (unparen(e)->kind == N_CALL || unparen(e)->kind == N_ALLOC ||
                           unparen(e)->kind == N_ALLOC_SLICE || unparen(e)->kind == N_SPAWN ||
                           unparen(e)->kind == N_SHARE)) {
        error_node(e, "the owned value this makes is never released");
        diag_label("made here and never stored");
        diag_help("store it in an owned variable first; it is released when that "
                  "variable's scope ends");
    }
    return false;
}

/* --- array parameters of their length (borrow T a[N], 4.4) --------------------------
 * The argument holds at least N elements: an array as long (or longer), a
 * parameter of the kind as long, or a slice, its length checked when the
 * call is made (the program stops when it is shorter). */
static void fixed_arg(struct type *to, struct node *e, const char *what, bool null)
{
    struct type *from = e->type;
    long n = to->fixed;
    bool mut = to->own == OWN_BORROW_MUT;
    struct node *u = unparen(e);
    if (null) {
        error_node(e, "NULL where %s needs %ld elements", what, n);
        diag_label("NULL here");
        return;
    }
    e->borrow_mut_use = mut, e->lent = true;
    if (e->kind == N_STR) {
        error_node(e, "%s needs an array of %ld elements, not a string", what, n);
        diag_label("a string's length is its own");
        diag_help("copy it into a char[%ld] first (snprintf(buf, \"%%s\", ...), copy())", n);
        return;
    }
    if (from->kind == TY_ARRAY || (from->kind == TY_PTR && from->fixed > 0)) {
        long have = from->kind == TY_ARRAY ? from->arrlen : from->fixed;
        if (!type_same(to->base, from->base) || !type_words(to->base, from->base, !mut)) {
            error_node(e, "%s needs %s, found %s", what, type_pc(to), type_pc(from));
            diag_label("elements of another type");
        } else if (have < 0) {
            error_node(e, "%s needs %ld elements, and this array's length is not known while compiling",
                       what, n);
            diag_help("lend it as a slice (subslice), whose length is checked when the call is made");
        } else if (have < n) {
            error_node(e, "%s needs %ld elements, this has %ld", what, n, have);
            diag_label("%ld elements", have);
            diag_help("give it an array of %ld or more", n);
        } else if (mut && (from->base->is_const || (from->kind == TY_PTR && from->own != OWN_BORROW_MUT) ||
                           read_only_via(e))) {
            error_node(e, "%s needs a borrow mut", what);
            diag_label("%s may only be read", type_pc(from));
        }
        return;
    }
    if (from->kind == TY_SLICE) {
        if (!type_same(to->base, from->base) || !type_words(to->base, from->base, !mut)) {
            error_node(e, "%s needs %s, found %s", what, type_pc(to), type_pc(from));
            diag_label("elements of another type");
            return;
        }
        if (mut && (!slice_mut(from) || read_only_via(e))) {
            error_node(e, "%s needs a borrow mut", what);
            diag_label("%s may only be read", type_pc(from));
            return;
        }
        need_nonnull(e);
        of_temporary(e, what);          /* read by a statement before the call */
        const char *fail = fmt("pc_fail(%s, \"a slice shorter than the array parameter\", ", where(e->first));
        if (split_param(u)) {
            edit_skip(e->pf, e->pl, fmt("(pc_n_%s >= %ldu ? (void)0 : %spc_n_%s, %ldu), pc_p_%s)", u->name, n, fail,
                                        u->name, n, u->name));
        } else {
            int k = ++ntemp;
            edit_skip_pieces(e->pf, e->pl, pieces(
                piece_text("({ __typeof__("), piece_range(e->pf, e->pl), piece_text(fmt(") pc_a%d = (", k)),
                piece_range(e->pf, e->pl),
                piece_text(fmt("); pc_a%d.len >= %ldu ? (void)0 : %spc_a%d.len, %ldu); pc_a%d.ptr; })", k, n, fail, k,
                               n, k)), NULL));
        }
        return;
    }
    error_node(e, "%s needs %s", what, type_pc(to));
    diag_label("this is %s", type_pc(from));
    diag_help("give it an array of %ld or more, or a slice", n);
}

/* --- C strings (4.11) ---------------------------------------------------------------
 * A const char * parameter (a safe declaration's: C reads up to a NUL)
 * takes a string literal, or characters with a NUL among them: a slice or
 * an array of char, or an array parameter, checked when the call is made
 * (pc_cstr: memchr over its length). */
static void cstr_arg(struct node *e, const char *what, bool null)
{
    struct type *from = e->type;
    struct node *u = unparen(e);
    if (null) {
        error_node(e, "NULL where %s is a C string", what);
        diag_label("NULL here");
        return;
    }
    if (e->kind == N_STR)
        return;                         /* its NUL is C's */
    bool chars = from && from->base && from->base->kind == TY_INT && from->base->spelling &&
                 !strcmp(from->base->spelling, "char");
    const char *w = where(e->first);
    e->lent = true;
    if (chars && from->kind == TY_ARRAY && from->arrlen >= 0) {      /* its length is sizeof: not evaluated */
        edit_skip_pieces(e->pf, e->pl, pieces(piece_text("pc_cstr("), piece_range(e->pf, e->pl),
                                              piece_text(", PC_COUNT("), piece_range(e->pf, e->pl),
                                              piece_text(fmt("), %s)", w)), NULL));
        return;
    }
    if (chars && from->kind == TY_PTR && from->fixed > 0) {
        edit_skip_pieces(e->pf, e->pl, pieces(piece_text("pc_cstr("), piece_range(e->pf, e->pl),
                                              piece_text(fmt(", %ldu, %s)", from->fixed, w)), NULL));
        return;
    }
    if (chars && from->kind == TY_SLICE) {
        need_nonnull(e);
        of_temporary(e, what);          /* read by a statement before the call */
        if (split_param(u)) {
            edit_skip(e->pf, e->pl, fmt("pc_cstr(pc_p_%s, pc_n_%s, %s)", u->name, u->name, w));
        } else {
            int k = ++ntemp;
            edit_skip_pieces(e->pf, e->pl, pieces(
                piece_text("({ __typeof__("), piece_range(e->pf, e->pl), piece_text(fmt(") pc_a%d = (", k)),
                piece_range(e->pf, e->pl),
                piece_text(fmt("); pc_cstr(pc_a%d.ptr, pc_a%d.len, %s); })", k, k, w)), NULL));
        }
        return;
    }
    error_node(e, "%s is a C string, and this is %s", what, type_pc(from));
    diag_label("C reads it up to a NUL, which nothing here promises");
    diag_help("give it a string, or a Slice<char> or char array with a NUL in it (snprintf ends what it "
              "writes with one)");
}

/* --- arithmetic with a defined result (4.9) ------------------------------------ */

static bool arith_int(const struct type *t)
{
    return t && (t->kind == TY_INT || t->kind == TY_ENUM || t->kind == TY_BOOL) && !t->atomic &&
           !(t->spelling && strstr(t->spelling, "128"));
}

/* where the arithmetic rules apply: safe code that runs (not sizeof's
 * operand, not a constant expression outside a function) */
static bool arith_checked(const struct node *e)
{
    return e->pc && !e->in_unsafe && fn && !unevaluated;
}

/* an integer constant expression: C computes it while compiling (a case
 * label, a static's value, an enumerator), and refuses one without a
 * defined result itself; nothing is lowered in it */
bool const_expr(const struct node *e)
{
    if (!e)
        return true;
    switch (e->kind) {
    case N_NUM:
    case N_CHAR:
    case N_SIZEOF:
    case N_ALIGNOF:
        return true;
    case N_IDENT:
        return e->sym && (e->sym->kind == S_ENUMC || e->sym->is_constexpr);
    case N_BUILTIN:
        return !strcmp(e->name, "__builtin_offsetof") || !strcmp(e->name, "__builtin_types_compatible_p");
    case N_UNARY:
        return strcmp(e->op, "&") && strcmp(e->op, "*") && const_expr(e->a);
    case N_CAST:
        return const_expr(e->a);
    case N_BINARY:
        return const_expr(e->a) && const_expr(e->b);
    case N_COND:
        return const_expr(e->a) && const_expr(e->b) && const_expr(e->c);
    default:
        return false;
    }
}

/* the bits of x after C's promotions, when the front can tell: int or long */
static int promoted_bits(const struct type *t)
{
    return t && t->spelling && strstr(t->spelling, "long") ? 64 : 32;
}

/* the checks of x / y and x % y (pc_xN, pc_yN, the operands in their common
 * type): y == 0, and the one quotient that does not fit, MIN / -1; each
 * stops the program (4.7) */
static const char *div_checks(int n, int at, const struct type *a, const struct type *b)
{
    const char *w = where(at);
    /* the common type after C's conversions: the wider one's sign, and
     * unsigned when they are as wide and one is (char, short, bool and
     * enums promote to int) */
    int ba = promoted_bits(a), bb = promoted_bits(b);
    bool ua = a->is_unsigned && (ba == 64 || strstr(a->spelling ? a->spelling : "", "int"));
    bool ub = b->is_unsigned && (bb == 64 || strstr(b->spelling ? b->spelling : "", "int"));
    if (a->kind != TY_INT)
        ua = false;
    if (b->kind != TY_INT)
        ub = false;
    bool sgn = ba != bb ? !(ba > bb ? ua : ub) : !ua && !ub;
    int bits = ba > bb ? ba : bb;
    if (!sgn)
        return fmt("pc_y%d == 0 ? pc_stop(%s, \"division by zero\") : (void)0; ", n, w);
    return fmt("pc_y%d == 0 ? pc_stop(%s, \"division by zero\") : pc_y%d == -1 && pc_x%d == %s ? "
               "pc_stop(%s, \"division overflow\") : (void)0; ",
               n, w, n, n, bits == 64 ? "(-9223372036854775807L - 1)" : "(-2147483647 - 1)", w);
}

/* x / y, x % y: a divisor the front cannot see is not 0 is checked */
static void lower_div(struct node *e, struct type *a, struct type *b)
{
    if (!arith_checked(e) || !arith_int(a) || !arith_int(b))
        return;
    long d = const_value(e->b);
    if (d == 0) {
        error_node(e->b, "%s by zero", e->op[0] == '/' ? "division" : "remainder");
        diag_label("this is 0");
        return;
    }
    if (d > 0 || (const_expr(e->a) && const_expr(e->b)))
        return;                 /* a positive constant: nothing to check */
    int n = ++ntemp;
    const char *op = e->op[0] == '/' ? "/" : "%";
    edit_skip_pieces(e->first, e->last, pieces(
        piece_text("({ __typeof__(("), piece_range(e->a->pf, e->a->pl), piece_text(fmt(") %s (", op)),
        piece_range(e->b->pf, e->b->pl), piece_text(fmt(")) pc_x%d = (", n)), piece_range(e->a->pf, e->a->pl),
        piece_text(fmt("), pc_y%d = (", n)), piece_range(e->b->pf, e->b->pl), piece_text("); "),
        piece_text(div_checks(n, e->b->first, a, b)), piece_text(fmt("pc_x%d %s pc_y%d; })", n, op, n)), NULL));
}

/* x /= y, x %= y: the same checks, x reached once */
static void lower_div_assign(struct node *e, struct type *a, struct type *b)
{
    if (!arith_checked(e) || !arith_int(a) || !arith_int(b))
        return;
    long d = const_value(e->b);
    if (d == 0) {
        error_node(e->b, "%s by zero", e->op[0] == '/' ? "division" : "remainder");
        diag_label("this is 0");
        return;
    }
    if (d > 0)
        return;
    int n = ++ntemp;
    const char *op = e->op[0] == '/' ? "/" : "%";
    if (pure(e->a)) {
        /* read twice, as written (a bit-field has no address) */
        edit_skip_pieces(e->first, e->last, pieces(
            piece_text("({ __typeof__(("), piece_range(e->a->pf, e->a->pl), piece_text(fmt(") %s (", op)),
            piece_range(e->b->pf, e->b->pl), piece_text(fmt(")) pc_x%d = (", n)), piece_range(e->a->pf, e->a->pl),
            piece_text(fmt("), pc_y%d = (", n)), piece_range(e->b->pf, e->b->pl), piece_text("); "),
            piece_text(div_checks(n, e->b->first, a, b)), piece_range(e->a->pf, e->a->pl),
            piece_text(fmt(" = pc_x%d %s pc_y%d; })", n, op, n)), NULL));
        return;
    }
    edit_skip_pieces(e->first, e->last, pieces(
        piece_text("({ __typeof__(&("), piece_range(e->a->pf, e->a->pl), piece_text(fmt(")) pc_p%d = &(", n)),
        piece_range(e->a->pf, e->a->pl), piece_text(fmt("); __typeof__(*pc_p%d %s (", n, op)),
        piece_range(e->b->pf, e->b->pl), piece_text(fmt(")) pc_x%d = *pc_p%d, pc_y%d = (", n, n, n)),
        piece_range(e->b->pf, e->b->pl), piece_text("); "), piece_text(div_checks(n, e->b->first, a, b)),
        piece_text(fmt("*pc_p%d = pc_x%d %s pc_y%d; })", n, n, op, n)), NULL));
}

/* x << n, x >> n: a count the front cannot see is below the width is
 * taken modulo the width, as the processor does (C leaves it undefined) */
static void lower_shift(struct node *e, struct node *x, struct node *cnt, struct type *a, struct type *b)
{
    if (!arith_checked(e) || !arith_int(a) || !arith_int(b))
        return;
    long c = const_value(cnt);
    if (c >= 0 && c < 32)
        return;
    if (c >= 0) {
        if (c >= promoted_bits(a)) {
            error_node(cnt, "a shift by %ld of a %d-bit value", c, promoted_bits(a));
            diag_label("not below %d", promoted_bits(a));
            if (promoted_bits(a) == 32)
                diag_help("shift a wider type (cast the value to unsigned long first), or by less");
        }
        if (promoted_bits(a) == 64)
            return;
    }
    if (const_expr(x) && const_expr(cnt))
        return;
    edit_pre(cnt->pf, "((");
    edit_post(cnt->pl, ") & (sizeof((");
    edit_post_range(cnt->pl, x->pf, x->pl);
    edit_post(cnt->pl, ") + 0) * 8 - 1))");
}

/* a safe function c (Personal C's) given to a function pointer of C's type
 * f: 0 when lowered it takes what f passes (a pointer as borrow where C's
 * is const, borrow mut where it is not, never owned, shared or a slice;
 * the rest the same type) and returns f's plain value; the parameter that
 * differs (1: the first), or -1 */
static int c_callback_mismatch(const struct type *f, const struct type *c)
{
    if (f->nparams != c->nparams || f->variadic != c->variadic)
        return -1;
    for (int i = 0; i < f->nparams; i++) {
        const struct type *ct = f->params[i].type, *pt = c->params[i].type;
        if (pt->kind == TY_SLICE)
            return i + 1;
        if (pt->kind == TY_PTR) {
            if (ct->kind != TY_PTR || pt->own == OWN_OWNED || pt->own == OWN_SHARED || pt->guard ||
                !type_same(pt->base, ct->base) || type_is_func_ptr(pt))
                return i + 1;
            bool c_const = ct->base && ct->base->is_const;
            if (pt->own == OWN_BORROW ? !c_const : pt->own == OWN_BORROW_MUT ? c_const : false)
                return i + 1;
            continue;
        }
        if (!type_same(pt, ct))
            return i + 1;
    }
    if (!type_same(f->base, c->base) || type_owns(c->base) || type_is_borrow(c->base))
        return -1;
    return 0;
}

/* a condition: a slice is true when its pointer is not NULL */
static void cond1(struct node *e)
{
    expr(e);
    unkept(e);
    if (e->type && e->type->kind == TY_SLICE) {
        edit_pre(e->pf, "(");
        edit_post(e->pl, ").ptr");
    }
}

/* the target of =, ++, --, written */
static void written(struct node *t)
{
    struct node *u = unparen(t);
    u->write_use = true;
    if (!u->pc || u->in_unsafe)
        return;
    if (u->kind == N_IDENT && u->sym && u->type && u->type->guard) {
        error_at(&toks[u->first], "'%s' is a LockGuard: it is not assigned", u->name);
        diag_label("assigned here");
        diag_help("unlock(%s) lets go of its lock; another lock() goes in a LockGuard of its own", u->name);
    } else if (u->kind == N_IDENT && u->sym && u->type &&
        ((u->type->kind == TY_PTR && (u->type->own == OWN_BORROW || u->type->own == OWN_BORROW_MUT)) ||
         (u->type->kind == TY_SLICE && u->type->own != OWN_OWNED))) {
        error_at(&toks[u->first], "'%s' is a borrow: a borrow is not assigned again", u->name);
        diag_label("assigned here");
        diag_help("declare another variable for the new borrow");
    }
    const struct node *ro = read_only_via(u);
    if (u->kind == N_INDEX && u->a->kind == N_STR) {
        error_node(u, "this writes a string's characters");
        diag_label("a string literal is read only");
        diag_help("copy the string into an array first: char s[] = \"...\";");
    } else if (ro) {
        error_node(u, "this writes through %s, which may only be read", type_pc(ro->type));
        diag_label("written here");
        if (ro->type->kind == TY_PTR && ro->type->own == OWN_SHARED)
            diag_help("what a shared pointer points at is read only: change it through a Mutex<T> or an "
                      "Atomic<T> in it");
        else
            diag_help("it needs a borrow mut");
    } else if (u->kind == N_MEMBER && !strcmp(u->op, ".")) {
        written(u->a);
    }
}

/* a field moved out or released by e is left NULL: written, so not through
 * what may only be read */
static void moved_out(const struct node *e, const struct node *x)
{
    const struct node *ro = (x->kind == N_MEMBER || x->kind == N_INDEX) && e->pc ? read_only_via(x) : NULL;
    if (!ro)
        return;
    error_node(e, "'%s' is %s through %s, which may only be read", is_place(x) ? place_text(x) : expr_text(x),
               e->kind == N_MOVE ? "moved out" : "released", type_pc(ro->type));
    diag_label("the %s is left NULL: a write", x->kind == N_INDEX ? "element" : "field");
    if (ro->type->kind == TY_PTR && ro->type->own == OWN_SHARED)
        diag_help("what a shared pointer points at is read only: keep what changes in a Mutex<T> in it");
    else if (x->kind == N_INDEX)
        diag_help("move an element out through a borrow mut slice or an owned one");
    else
        diag_help("move a field out through a borrow mut or an owned pointer");
}

static bool union_read_ok(struct node *m)
{
    return m->write_use;
}

/* whether the tree n assigns, moves or takes the address of sym */
static struct node *change_ok;  /* an index x++ asked about: its own change does not count */

/* v of v.f.g (only '.', at least one): a local variable, else NULL */
static struct sym *dot_root(const struct node *e)
{
    e = unparen((struct node *)e);
    if (!e || e->kind != N_MEMBER || !e->op || strcmp(e->op, "."))
        return NULL;
    while (e && e->kind == N_MEMBER && e->op && !strcmp(e->op, "."))
        e = unparen(e->a);
    return is_local_var(e) ? e->sym : NULL;
}

/* a struct with no union in it at any depth (through fields and arrays):
 * one field's bytes are no other's */
static bool struct_plain(const struct type *t, int depth)
{
    while (t && t->kind == TY_ARRAY)
        t = t->base;
    if (!t || t->kind == TY_UNION)
        return false;
    if (t->kind != TY_STRUCT)
        return true;
    if (!t->tag || !t->tag->complete || depth > 8)
        return false;
    for (int i = 0; i < t->tag->nfields; i++)
        if (t->tag->fields[i].in_union || !struct_plain(t->tag->fields[i].type, depth + 1))
            return false;
    return true;
}

/* before a function is checked: each local variable whose address (of it
 * or of a part, &v, &v.f, &v.a[i]) is taken other than as an argument of
 * a call, by name, of a function of Personal C's types to a borrow pointer
 * parameter, whose borrow ends with the call (4.3), addr_escapes; what
 * such an address reaches may change behind the variable's name (a borrow
 * kept, a raw pointer). Its known checks of fields (index_key) need it
 * for the whole function, a loop's later statements running before its
 * earlier ones */
static void escapes_scan(struct node *n, bool lent)
{
    if (!n)
        return;
    if (n->kind == N_UNARY && n->op && !strcmp(n->op, "&") && !lent) {
        int k;
        struct sym **r = expr_roots(n->a, &k);
        for (int i = 0; i < k; i++)
            r[i]->addr_escapes = true;
        if (n->a->kind == N_IDENT && n->a->sym)
            n->a->sym->addr_taken = true;
    }
    if (n->kind == N_CALL) {
        struct node *uc = unparen(n->a);
        struct type *f = uc && uc->kind == N_IDENT && uc->sym && uc->sym->kind == S_FUNC ? type_func_of(uc->sym->type)
                                                                                           : NULL;
        escapes_scan(n->a, false);
        for (int i = 0; i < n->nlist; i++) {
            struct type *pt = f && f->safe && i < f->nparams ? f->params[i].type : NULL;
            struct node *a = unparen(n->list[i]);
            bool l = pt && pt->kind == TY_PTR && (pt->own == OWN_BORROW || pt->own == OWN_BORROW_MUT) &&
                     a->kind == N_UNARY && a->op && !strcmp(a->op, "&");
            escapes_scan(a, l);
        }
        return;
    }
    escapes_scan(n->a, false);
    escapes_scan(n->b, false);
    escapes_scan(n->c, false);
    escapes_scan(n->d, false);
    for (int i = 0; i < n->nlist; i++)
        escapes_scan(n->list[i], false);
}

static bool changes(struct node *n, struct sym *sym)
{
    if (!n || n == change_ok)
        return false;
    switch (n->kind) {
    case N_ASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        if (expr_root(n->a) == sym && unparen(n->a)->kind == N_IDENT)
            return true;
        /* a field of it, at any depth through '.': the whole of it (a
           known check of v.f names v) */
        if (dot_root(n->a) == sym)
            return true;
        break;
    case N_UNARY:
        if (!strcmp(n->op, "&") && expr_root(n->a) == sym)
            return true;
        break;
    case N_MOVE:
    case N_RELEASE:
        if (expr_root(n->a) == sym)
            return true;
        break;
    case N_CALL:
        /* passed as a borrow mut (a slice to a mutable parameter) */
        break;
    case N_ASM:
    case N_BUILTIN:
        /* not followed (unsafe { } only): what it names it may change */
        for (int i = n->first; i <= n->last; i++)
            if (toks[i].kind == T_IDENT && !strcmp(toks[i].text, sym->name))
                return true;
        break;
    }
    if (changes(n->a, sym) || changes(n->b, sym) || changes(n->c, sym) || changes(n->d, sym))
        return true;
    for (int i = 0; i < n->nlist; i++)
        if (changes(n->list[i], sym))
            return true;
    return false;
}

static bool is_proven(struct node *base, struct node *index)
{
    base = unparen(base);
    index = unparen(index);
    if (!is_local_var(index))
        return false;
    /* an array's length is its type's: what names it may be any expression */
    long n = base->type && base->type->kind == TY_ARRAY ? base->type->arrlen : -1;
    for (int i = 0; i < nproven; i++)
        if (proven[i].i == index->sym &&
            (proven[i].s ? is_local_var(base) && proven[i].s == base->sym : proven[i].n <= n))
            return true;
    return false;
}

/* for (T i = 0; i < len(s) [&& ...]; i++), or i < N a constant: proven in
 * the body if neither i nor s changes there */
static bool for_proves(struct node *f, struct proven *p)
{
    struct node *init = f->a, *c = f->b, *step = f->c;
    /* the loop runs only while every operand of a && holds: the first is enough */
    while (c && c->kind == N_BINARY && !strcmp(c->op, "&&"))
        c = unparen(c->a);
    struct sym *i = NULL;
    long most = 0;              /* what i counts to without a wrap below 0 */
    if (init && init->kind == N_DECL && init->nlist == 1 && init->list[0]->a && narrow_int(init->list[0]->type)) {
        const struct type *t = init->list[0]->type;
        most = strstr(t->spelling, "char") ? 127 : strstr(t->spelling, "short") ? 32767 : 2147483647;
        long from = const_value(init->list[0]->a);
        if (from >= 0 && (t->is_unsigned || from <= most))
            i = init->list[0]->sym;
        if (t->is_unsigned)
            most = 2147483647;      /* a wrap is to 0; const_value goes no further */
    }
    if (!i || !c || c->kind != N_BINARY || strcmp(c->op, "<"))
        return false;
    struct node *ci = unparen(c->a), *cl = unparen(c->b);
    if (!is_local_var(ci) || ci->sym != i)
        return false;
    struct sym *s = NULL;
    long n = -1;
    if (cl->kind == N_LEN && is_local_var(unparen(cl->a)))
        s = unparen(cl->a)->sym;
    else if ((n = const_value(cl)) < 0 || n > most)
        return false;           /* (i < len(s) compares i unsigned: a wrap below 0 ends the loop) */
    if (!step)
        return false;
    struct node *st = unparen(step);
    if (!((st->kind == N_POSTINC || st->kind == N_PREINC) && unparen(st->a)->sym == i))
        return false;
    if (changes(f->d, i) || changes(f->b, i) || i->addr_taken ||
        (s && (changes(f->d, s) || changes(f->b, s) || s->addr_taken)))
        return false;
    p->i = i;
    p->s = s;
    p->n = n;
    return true;
}

/* --- a check made once (PERSONALC.md 6) -------------------------------------------
 * An index checked against a bound holds until a variable the index or the
 * slice reads changes: a later check of it is left out (known), and two of
 * it in one expression are made once, before the expression (made). Only
 * indexes of local variables (no address taken), numbers and arithmetic,
 * and a slice that is a local variable, take part. */
struct known {
    const char *key;
    struct sym *deps[8];
    int ndeps;
    bool dead;
    long n;
    double lo, hi;              /* a float's (float_known): it is not below lo, not above hi */
    bool number;                /* and no NaN */
};
static struct known known[128];
static int nknown, known_off;
struct made {
    struct node *e;
    const char *key;
    struct sym *deps[8];
    int ndeps;
    bool uncond, slice;
    long n;
    struct piece *pre, *post;   /* an array's check, to take back: its first npre pieces, and post */
    int npre;
};
static struct made made[128];
static int nmade, cond_ctx;

/* an integer type no wider than long: (pc_size)x is then x's value for
 * every x >= 0 and huge for every x < 0 (not __int128, _BitInt) */
static bool narrow_int(const struct type *t)
{
    return t && t->kind == TY_INT && t->spelling && !strstr(t->spelling, "128") &&
           !strstr(t->spelling, "_BitInt");
}

/* a local variable or a field of one as a key, itself in deps; NULL when
 * something else than its name may change it */
static const char *place_key(const struct node *e, struct made *m)
{
    if (e->kind == N_IDENT) {
        if (!is_local_var(e) || e->sym->addr_taken || m->ndeps == 8)
            return NULL;
        m->deps[m->ndeps++] = e->sym;
        return fmt("#%p", (void *)e->sym);
    }
    /* v.f of a local struct whose address is only lent to calls,
       with no union in it: only an assignment to v or its fields, a
       move of it or its address changes v.f (changes) */
    struct sym *r = dot_root(e);
    const struct node *v = e;
    while (v->kind == N_MEMBER)
        v = unparen(v->a);
    if (!r || r->addr_escapes || m->ndeps == 8 || e->type->atomic || e->type->is_volatile || !v->type ||
        v->type->is_volatile || v->type->kind != TY_STRUCT || !struct_plain(v->type, 0))
        return NULL;
    m->deps[m->ndeps++] = r;
    const char *path = "";
    for (v = e; v->kind == N_MEMBER; v = unparen(v->a))
        path = fmt(".%s%s", v->name, path);
    return fmt("#%p%s", (void *)r, path);
}

/* the index as a key (each variable by its symbol), its variables in deps;
 * only narrow integers (a fact is about (pc_size)x, the access reads x) */
static const char *index_key(const struct node *e, struct made *m)
{
    if (!e)
        return NULL;
    switch (e->kind) {
    case N_IDENT:
    case N_MEMBER:
        return narrow_int(e->type) ? place_key(e, m) : NULL;
    case N_NUM:
    case N_CHAR:
        return toks[e->first].text;
    case N_CAST: {
        const char *a = index_key(e->a, m);
        if (!a || !narrow_int(e->type))
            return NULL;
        return fmt("(%s%s)%s", e->type->is_unsigned ? "u" : "", e->type->spelling ? e->type->spelling : "?", a);
    }
    case N_UNARY:
        if (strcmp(e->op, "-") && strcmp(e->op, "~") && strcmp(e->op, "+"))
            return NULL;
        const char *u = index_key(e->a, m);
        return u ? fmt("%s(%s)", e->op, u) : NULL;
    case N_BINARY: {
        static const char *ok[] = {"+", "-", "*", "/", "%", "<<", ">>", "&", "|", "^", NULL};
        bool fine = false;
        for (int i = 0; ok[i]; i++)
            fine |= !strcmp(e->op, ok[i]);
        const char *a = fine ? index_key(e->a, m) : NULL, *b = a ? index_key(e->b, m) : NULL;
        return b ? fmt("(%s%s%s)", a, e->op, b) : NULL;
    }
    }
    return NULL;
}

/* whether e (an index of b) takes part; its key and variables in m. An
 * index x++ or x-- is x's value: it takes part for a check known of x,
 * never made of it (ix: what is keyed) */
static bool check_key(struct node *e, struct type *b, struct made *m)
{
    *m = (struct made){ .e = e };
    struct node *ix = e->b;
    if (ix->kind == N_POSTINC || ix->kind == N_POSTDEC)
        ix = ix->a;
    const char *k = index_key(ix, m);
    if (!k)
        return false;
    if (b->kind == TY_SLICE) {
        struct node *s = e->a;
        if (!is_local_var(s) || s->sym->addr_taken || m->ndeps == 8)
            return false;
        m->deps[m->ndeps++] = s->sym;
        m->slice = true;
        m->key = fmt("s%p[%s]", (void *)s->sym, k);
    } else {
        if (b->arrlen < 0)
            return false;
        m->n = b->arrlen;
        m->key = fmt("a[%s]", k);       /* an array's bound is its type's: in n */
    }
    return true;
}

static void add_known(const struct made *m)
{
    if (nknown == 128)
        return;
    known[nknown] = (struct known){ .key = m->key, .ndeps = m->ndeps, .n = m->slice ? -1 : m->n };
    memcpy(known[nknown].deps, m->deps, sizeof m->deps);
    nknown++;
}

/* the full expressions being checked (a statement expression's inside another) */
static struct node *fulls[32];
static int nfulls;

/* whether m's check holds: the same index of the same slice, or of an
 * array no shorter than a bound known for it */
static bool is_known(const struct made *m)
{
    for (int i = 0; !known_off && i < nknown; i++) {
        if (known[i].dead || strcmp(known[i].key, m->key))
            continue;
        if (!m->slice && (known[i].n < 0 || known[i].n > m->n))
            continue;
        /* not when the expression it is in changes what it reads */
        for (int f = 0; f < nfulls; f++)
            for (int d = 0; d < known[i].ndeps; d++)
                if (changes(fulls[f], known[i].deps[d]))
                    return false;
        return true;
    }
    return false;
}

static bool post_index(const struct node *e)
{
    return e->b->kind == N_POSTINC || e->b->kind == N_POSTDEC;
}

/* whether the check of index e (key m) is known here */
static bool known_index(struct node *e, struct made *m)
{
    change_ok = post_index(e) ? e->b : NULL;
    bool r = is_known(m);
    change_ok = NULL;
    return r;
}

static void kill_changed(struct node *n)
{
    for (int i = 0; i < nknown; i++)
        for (int d = 0; !known[i].dead && d < known[i].ndeps; d++)
            if (changes(n, known[i].deps[d]))
                known[i].dead = true;
}

static void kill_all(void)
{
    for (int i = 0; i < nknown; i++)
        known[i].dead = true;
}

static bool has_call(const struct node *n)
{
    if (!n)
        return false;
    if (n->kind == N_CALL || n->kind == N_COPY || n->kind == N_STMTEXPR || n->kind == N_ALLOC || n->kind == N_ALLOC_SLICE ||
        n->kind == N_RELEASE || n->kind == N_BUILTIN || n->kind == N_ATOMIC || n->kind == N_SYNC ||
        n->kind == N_SPAWN)
        return true;
    if (has_call(n->a) || has_call(n->b) || has_call(n->c) || has_call(n->d))
        return true;
    for (int i = 0; i < n->nlist; i++)
        if (has_call(n->list[i]))
            return true;
    return false;
}

/* whether evaluating n twice would do something twice */
static bool side_effects(const struct node *n)
{
    if (!n)
        return false;
    switch (n->kind) {
    case N_ASSIGN:
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:         /* (a release counts as a call; a move is always given to one, or assigned) */
        return true;
    }
    if (has_call(n) || side_effects(n->a) || side_effects(n->b) || side_effects(n->c) || side_effects(n->d))
        return true;
    for (int i = 0; i < n->nlist; i++)
        if (side_effects(n->list[i]))
            return true;
    return false;
}

static bool deps_changed(struct node *x, const struct made *m)
{
    for (int d = 0; d < m->ndeps; d++)
        if (changes(x, m->deps[d]))
            return true;
    return false;
}

/* the access of m->e with no check (its check made elsewhere) */
static void unchecked(struct made *m)
{
    struct node *e = m->e;
    if (!m->slice) {
        /* an array's a[i] is plain C: only a check already made is taken back */
        pieces_blank(m->pre, m->npre);
        pieces_blank(m->post, 1);
        return;
    }
    /* the edit belongs to the access (made later, from full_end, too), so a
     * copy of it (a[s[j]]'s index) carries it */
    int of = edit_of, ol = edit_ol;
    edit_of = e->first;
    edit_ol = e->last;
    edit_skip_pieces(e->first, e->last, pieces(
        m->slice ? slice_part(e->a, "ptr") : pieces(piece_text("("), piece_range(e->a->pf, e->a->pl),
                                                    piece_text(")"), NULL),
        piece_text("["), piece_range(e->b->pf, e->b->pl), piece_text("]"), NULL));
    edit_of = of;
    edit_ol = ol;
}

static int full_start(void)
{
    return nmade;
}

/* the end of the full expression x: its repeated checks made once before
 * it (when nothing in it calls or changes their variables, and it is a
 * scalar, so no copy of its text is made), what it changes forgotten, its
 * checks known after it */
static void full_end(struct node *x, int start, bool hoist, bool learn)
{
    bool scalar = x && x->type && (x->type->kind == TY_INT || x->type->kind == TY_FLOAT ||
                                   x->type->kind == TY_PTR || x->type->kind == TY_VOID);
    if (hoist && scalar && !has_call(x))
        for (int i = start; i < nmade; i++) {
            if (!made[i].uncond || !made[i].e || deps_changed(x, &made[i]))
                continue;
            int same = 0;
            for (int j = i + 1; j < nmade; j++)
                same += made[j].uncond && made[j].e && made[j].n == made[i].n && !strcmp(made[j].key, made[i].key);
            if (!same)
                continue;
            struct node *e = made[i].e;
            int lb = e->a->pl + 1;
            /* an array's length as C has it (sizeof), not as pecc read it */
            edit_pre_pieces(x->pf, pieces(
                piece_text("((pc_size)("), piece_range(e->b->pf, e->b->pl), piece_text(") < "),
                made[i].slice ? slice_part(e->a, "len")
                              : pieces(piece_text("PC_COUNT("), piece_range(e->a->pf, e->a->pl), piece_text(")"), NULL),
                piece_text(fmt(" ? (void)0 : pc_oob(%s, ", where(lb))),
                piece_range(e->b->pf, e->b->pl), piece_text(", "),
                made[i].slice ? slice_part(e->a, "len")
                              : pieces(piece_text("PC_COUNT("), piece_range(e->a->pf, e->a->pl), piece_text(")"), NULL),
                piece_text("), "), NULL));
            edit_post(x->pl, ")");
            for (int j = nmade - 1; j >= i; j--)
                if (made[j].uncond && made[j].e && made[j].n == made[i].n && !strcmp(made[j].key, made[i].key)) {
                    unchecked(&made[j]);
                    if (j > i)
                        made[j].e = NULL;
                }
        }
    if (x)
        kill_changed(x);
    for (int i = start; learn && i < nmade; i++)
        if (made[i].uncond && !deps_changed(x, &made[i]) && !is_known(&made[i]))
            add_known(&made[i]);
    nmade = start;
}

/* --- a float or a double made an integer (PERSONALC.md 4.9) --------------------------
 * C leaves it undefined when the value does not fit. Nothing is checked
 * when the program runs: the value is proven to fit here, from constants,
 * the types of the integers it is computed from and what the conditions
 * before it say (known, as the indexes'), or the conversion is refused;
 * saturate(T, x) clamps instead.
 *
 * Ranges are closed, computed in double and rounded outwards. FAR is no
 * bound: a range that reaches it proves nothing (so no NaN is in one: a
 * finite sum, product or quotient of finite numbers is none). */
#define FAR 1.7976931348623157e308
#define TWO31 2147483648.0
#define TWO53 9007199254740992.0
#define TWO63 9223372036854775808.0
struct range { double lo, hi; };
static bool nan_passes;         /* the last range asked for is known but for a NaN */
static void cond_facts(struct node *c, bool truth, struct node *whole);

static bool is_float(const struct type *t)
{
    return t && t->kind == TY_FLOAT;
}

/* 1: float, 2: double, 0: neither (long double, _Float128, _Complex...:
 * wider than the ranges, or no number) */
static int float_kind(const struct type *t)
{
    return !is_float(t) || t->atomic ? 0 : !strcmp(t->spelling, "float") ? 1 : !strcmp(t->spelling, "double") ? 2 : 0;
}

/* the type C computes a and b in, one of them a float at least */
static const struct type *wider_float(const struct type *a, const struct type *b)
{
    if (!is_float(a) || !is_float(b))
        return is_float(a) ? a : b;
    int ka = float_kind(a), kb = float_kind(b);
    return !ka ? a : !kb ? b : ka >= kb ? a : b;
}

/* the double next to v, above or below it */
static double beside(double v, bool above)
{
    long long bits;
    if (v == 0)
        return above ? 4.9406564584124654e-324 : -4.9406564584124654e-324;
    memcpy(&bits, &v, sizeof bits);
    bits += (v > 0) == above ? 1 : -1;
    memcpy(&v, &bits, sizeof v);
    return v;
}

/* r's values rounded to float */
static void to_single(struct range *r)
{
    if (r->lo < -3.4e38 || r->hi > 3.4e38) {
        *r = (struct range){ -FAR, FAR };
        return;
    }
    /* (a float's step is at most 2^-23 of it) */
    float lo = (float)r->lo, hi = (float)r->hi;
    if (lo > r->lo)
        r->lo -= (r->lo < 0 ? -r->lo : r->lo) * 2.4e-7 + 1e-44;
    else
        r->lo = lo;
    if (hi < r->hi)
        r->hi += (r->hi < 0 ? -r->hi : r->hi) * 2.4e-7 + 1e-44;
    else
        r->hi = hi;
}

/* an integer type's least value, and the first past its greatest */
static bool int_limits(const struct type *t, double *min, double *past)
{
    if (!narrow_int(t))
        return false;
    double p = strstr(t->spelling, "char") ? 128 : strstr(t->spelling, "short") ? 32768 :
               strstr(t->spelling, "long") ? TWO63 : TWO31;
    *min = t->is_unsigned ? 0 : -p;
    *past = t->is_unsigned ? 2 * p : p;
    return true;
}

/* an integer's range, and the type C computes it in: long or unsigned at
 * least where an operand is (pecc's types of + - ~ are not C's promotions) */
struct irange { double lo, hi; bool wide, uns; };

/* a result that its type may not hold is anything of the type (and, an
 * unsigned bit-field being an int in C, of the signed one) */
static void settle(struct irange *r)
{
    double p = r->wide ? TWO63 : TWO31;
    if (!(r->lo > -1e39 && r->hi < 1e39)) {
        *r = (struct irange){ -FAR, FAR, true, true };      /* of an __int128 or a _BitInt */
        return;
    }
    if (r->lo < (r->uns ? 0 : -p) || r->hi >= (r->uns ? 2 * p : p)) {
        r->lo = -p;
        r->hi = r->uns ? 2 * p : p;
    } else if (r->lo <= -TWO53 || r->hi >= TWO53) {
        r->lo = beside(r->lo, false);
        r->hi = beside(r->hi, true);
    }
}

static struct irange int_range(const struct node *e)
{
    struct irange any = { -FAR, FAR, true, true }, bit = { 0, 1, false, false }, a, b;
    const struct type *t = e->type;
    switch (e->kind) {
    case N_NUM: {
        char *end;
        const char *s = toks[e->first].text;
        unsigned long long v = strtoull(s, &end, 0);
        while (*end && strchr("uUlL", *end))
            end++;
        /* 0b1, 1'000: any number (some C libraries' strtoull reads 0b1, others stop at the b) */
        if (*end || (s[0] == '0' && (s[1] == 'b' || s[1] == 'B')))
            return any;
        a = (struct irange){ (double)v, (double)v, strstr(t->spelling, "long") != NULL, t->is_unsigned };
        settle(&a);
        return a;
    }
    case N_UNARY:
        if (!strcmp(e->op, "!"))
            return bit;
        if (!strcmp(e->op, "-")) {
            a = int_range(e->a);
            a = (struct irange){ -a.hi, -a.lo, a.wide, a.uns };
            settle(&a);
            return a;
        }
        if (strcmp(e->op, "*"))
            return any;                 /* + and ~ */
        break;
    case N_BINARY: {
        if (strchr("<>=!", e->op[0]) ? e->op[1] != e->op[0] || e->op[0] == '=' : e->op[1] == e->op[0])
            return bit;                 /* a comparison (not a shift), && and || */
        a = int_range(e->a);
        b = int_range(e->b);
        a.wide |= b.wide;
        a.uns |= b.uns;
        if (e->op[0] == '+') {
            a.lo += b.lo;
            a.hi += b.hi;
        } else if (e->op[0] == '-') {
            double lo = a.lo - b.hi;
            a.hi -= b.lo;
            a.lo = lo;
        } else if (e->op[0] != '*') {
            /* / % & | ^ << >>: any value of their type (settle) */
            a.hi = a.hi < 1e39 && b.hi < 1e39 ? 4 * TWO63 : FAR;
        } else {
            double p[4] = { a.lo * b.lo, a.lo * b.hi, a.hi * b.lo, a.hi * b.hi };
            a.lo = a.hi = p[0];
            for (int i = 1; i < 4; i++) {
                a.lo = p[i] < a.lo ? p[i] : a.lo;
                a.hi = p[i] > a.hi ? p[i] : a.hi;
            }
        }
        settle(&a);
        return a;
    }
    case N_IDENT:
        if (e->sym && e->sym->kind == S_VAR)
            break;
        return any;                     /* (an enumerator may be wider than its type here) */
    case N_CHAR:
    case N_MEMBER:
    case N_INDEX:
    case N_CALL:
    case N_CAST:
    case N_LEN:
    case N_SIZEOF:
    case N_SATURATE:
        break;
    default:
        return any;
    }
    if (t->kind == TY_BOOL)
        return bit;
    if (!int_limits(t, &a.lo, &a.hi))
        return any;
    a.wide = a.hi > 2 * TWO31;
    a.uns = t->is_unsigned && a.hi > TWO31;     /* (char and short become int) */
    a.hi = a.wide ? a.hi : a.hi - 1;
    return a;
}

/* what is known of the float variable (or field) e */
static bool float_known(const struct node *e, struct range *r)
{
    struct made m = { 0 };
    const char *k = float_kind(e->type) && !e->type->is_volatile ? place_key(e, &m) : NULL;
    bool number = false;
    *r = (struct range){ -FAR, FAR };
    k = k ? fmt("f%s", k) : NULL;
    for (int i = 0; k && !known_off && i < nknown; i++) {
        bool holds = !known[i].dead && !strcmp(known[i].key, k);
        /* not when the expression it is in changes it */
        for (int f = 0; holds && f < nfulls; f++)
            holds = !changes(fulls[f], known[i].deps[0]);
        if (!holds)
            continue;
        r->lo = known[i].lo > r->lo ? known[i].lo : r->lo;
        r->hi = known[i].hi < r->hi ? known[i].hi : r->hi;
        number |= known[i].number;
    }
    if (r->lo > -FAR && r->hi < FAR && !number)
        nan_passes = true;
    return number;
}

/* e's range, e a number of any type; false: not known, or it may be a NaN */
static bool float_range(struct node *e, struct range *r)
{
    struct range a, b;
    const struct type *t = e->type;
    *r = (struct range){ -FAR, FAR };
    if (t && (t->kind == TY_INT || t->kind == TY_BOOL || t->kind == TY_ENUM)) {
        struct irange i = int_range(e);
        *r = (struct range){ i.lo, i.hi };
        return true;
    }
    int k = float_kind(t);
    if (!k)
        return false;
    switch (e->kind) {
    case N_NUM: {
        const char *s = toks[e->first].text;
        char *end;
        double v = strtod(s, &end);
        if (*end && strcmp(end, "f") && strcmp(end, "F"))
            return false;
        *r = (struct range){ v, v };
        /* a whole number is exact; how the compiler rounds another is not relied on */
        if (v < TWO63 && v != (double)(unsigned long long)v)
            *r = (struct range){ beside(v, false), beside(v, true) };
        break;
    }
    case N_IDENT:
    case N_MEMBER:
        /* (a float's too: it is one, so its bounds are not rounded) */
        return float_known(e, r) && r->lo > -FAR && r->hi < FAR;
    case N_UNARY:
        if ((strcmp(e->op, "-") && strcmp(e->op, "+")) || !float_range(e->a, &a))
            return false;
        *r = e->op[0] == '-' ? (struct range){ -a.hi, -a.lo } : a;
        break;
    case N_CAST:
        if (!float_range(e->a, r))
            return false;
        break;
    case N_COMMA:
        if (!float_range(e->b, r))
            return false;
        break;
    case N_COND: {
        if (!e->b)
            return false;
        int keep = nknown;
        /* (nothing of what an arm changes) */
        cond_facts(e->a, true, e);
        bool known_both = float_range(e->b, &a);
        nknown = keep;
        cond_facts(e->a, false, e);
        known_both = float_range(e->c, &b) && known_both;
        nknown = keep;
        if (!known_both)
            return false;
        *r = (struct range){ a.lo < b.lo ? a.lo : b.lo, a.hi > b.hi ? a.hi : b.hi };
        break;
    }
    case N_BINARY: {
        if (!float_range(e->a, &a) || !float_range(e->b, &b))
            return false;
        if (k == 1) {
            to_single(&a);
            to_single(&b);
        }
        if (e->op[0] == '+') {
            *r = (struct range){ a.lo + b.lo, a.hi + b.hi };
        } else if (e->op[0] == '-') {
            *r = (struct range){ a.lo - b.hi, a.hi - b.lo };
        } else {
            bool div = e->op[0] == '/';
            if (div && b.lo <= 0 && b.hi >= 0)
                return false;
            double p[4] = { div ? a.lo / b.lo : a.lo * b.lo, div ? a.lo / b.hi : a.lo * b.hi,
                            div ? a.hi / b.lo : a.hi * b.lo, div ? a.hi / b.hi : a.hi * b.hi };
            *r = (struct range){ p[0], p[0] };
            for (int i = 1; i < 4; i++) {
                r->lo = p[i] < r->lo ? p[i] : r->lo;
                r->hi = p[i] > r->hi ? p[i] : r->hi;
            }
        }
        if (r->lo > -FAR && r->hi < FAR)
            *r = (struct range){ beside(r->lo, false), beside(r->hi, true) };
        break;
    }
    default:
        return false;
    }
    if (k == 1)
        to_single(r);
    return r->lo > -FAR && r->hi < FAR;
}

/* the float variable x is in r from here on */
static void add_float(const struct node *x, const struct range *r, bool number, struct node *whole)
{
    struct made m = { 0 };
    const char *k = float_kind(x->type) && !x->type->is_volatile ? place_key(x, &m) : NULL;
    if (!k || nknown == 128 || (whole && deps_changed(whole, &m)))
        return;
    known[nknown++] = (struct known){ .key = fmt("f%s", k), .deps = { m.deps[0] }, .ndeps = 1, .n = -1,
                                      .lo = r->lo, .hi = r->hi, .number = number };
}

/* what a comparison with a float says when it is truth: x's bounds, and
 * that it is no NaN when the comparison is true (each is false of a NaN,
 * but !=) */
static void float_facts(struct node *c, bool truth, struct node *whole)
{
    bool eq = !strcmp(c->op, "=="), ne = !strcmp(c->op, "!=");
    if (eq || ne ? eq != truth : c->op[0] != '<' && c->op[0] != '>')
        return;
    for (int side = 0; side < 2; side++) {
        struct node *x = side ? c->b : c->a, *y = side ? c->a : c->b;
        if (!is_float(x->type))
            continue;
        struct range r;
        if (!float_range(y, &r))
            r = (struct range){ -FAR, FAR };
        else if (float_kind(x->type) == 1 && !is_float(y->type))
            to_single(&r);              /* C compares the two as floats */
        if (!eq && !ne) {
            bool below = (c->op[0] == '<') == !side;    /* x < y or x <= y */
            bool same = c->op[1] == '=';
            if (!truth) {
                below = !below;
                same = !same;
            }
            if (below)
                r = (struct range){ -FAR, same || r.hi >= FAR ? r.hi : beside(r.hi, false) };
            else
                r = (struct range){ same || r.lo <= -FAR ? r.lo : beside(r.lo, true), FAR };
        }
        add_float(x, &r, truth || ne, whole);
    }
}

/* typeof of an expression, auto, _Atomic(T): a type that is not
 * worked out, and may be a double (parse.c says when it is an integer) */
static bool untracked(const struct type *t)
{
    return t && t->kind == TY_UNKNOWN && t->spelling && !t->integer &&
           (strstr(t->spelling, "typeof") || !strcmp(t->spelling, "auto") || strstr(t->spelling, "_Atomic"));
}

/* a limit as a constant of C */
static const char *limit_text(double v)
{
    return v >= TWO63 ? (v > TWO63 ? "18446744073709551616.0" : "9223372036854775808.0")
                      : fmt("%lld.0", (long long)v);
}

/* e, a float, given to what, a `to`: an integer holds it, or it is refused */
static void float_int(const struct type *to, struct node *e, const char *what)
{
    const struct type *from = e->type;
    bool number = to && (to->kind == TY_INT || to->kind == TY_ENUM);
    if (!to || !from || !e->pc || e->in_unsafe || unevaluated)
        return;
    /* (p->f of such a p is refused for p) */
    bool arrow = e->kind == N_MEMBER && e->op[0] == '-';
    if ((number && untracked(from) && !arrow) || (is_float(from) && to->kind == TY_UNKNOWN && (to->integer || untracked(to)))) {
        const struct type *u = number ? from : to;
        error_node(e, "'%s' is given to %s, and the type of %s is not worked out", expr_text(e), what,
                   number ? "the value" : "the target");
        diag_label("its type is %s: a double may not fit in an integer", u->spelling);
        diag_help("declare it with its type written out");
        return;
    }
    if (!number || !is_float(from))
        return;
    double min, past;
    struct range r;
    const char *tn = type_pc(type_unqual(to)), *x = expr_text(e);
    if (!int_limits(to, &min, &past)) {
        error_node(e, "'%s' is %s, and %s is %s", x, type_pc(from), what, tn);
        diag_label("whether it fits is not worked out");
        diag_help("make it a long first: saturate(long, x) clamps x to what a long holds");
        return;
    }
    nan_passes = false;
    bool known_range = float_range(e, &r);
    /* cut off towards 0, so all above min - 1 fits (min of 64 bits has no double just below) */
    if (known_range && r.hi < past && (min <= -TWO63 ? r.lo >= min : r.lo > min - 1))
        return;
    if (e->kind == N_NUM || (e->kind == N_UNARY && e->a->kind == N_NUM)) {
        error_node(e, "%s does not fit in %s, %s", x, what, tn);
        diag_label("%s holds more than %s and less than %s", tn, limit_text(min - 1), limit_text(past));
        return;
    }
    error_node(e, "'%s' is %s, and may not fit in %s, %s", x, type_pc(from), what, tn);
    if (!float_kind(from))
        diag_label("the range of %s is not followed", type_pc(type_unqual(from)));
    else if (known_range)
        diag_label("its range reaches past what %s holds", tn);
    else if (nan_passes)
        diag_label("it may be a NaN, of which every comparison is false");
    else
        diag_label("nothing before it proves its range");
    bool place = e->kind == N_IDENT || e->kind == N_MEMBER;
    const char *v = place ? x : "x";
    if (!float_kind(from))
        ;
    else if (nan_passes)
        diag_help("test that it is in range, not that it is out: if (!(%s >= a && %s <= b)) return ...;", v, v);
    else
        diag_help("%s: if (%s %s %s && %s < %s)",
                  place ? "test it first, in a local variable" : "keep it in a local variable x and test that", v, min <= -TWO63 ? ">=" : ">",
                  min <= -TWO63 ? "-9223372036854775808.0" : limit_text(min - 1), v, limit_text(past));
    diag_help("saturate(%s, %s) clamps it: the nearest value %s holds, and 0 for a NaN", tn, place ? x : "...", tn);
}

/* an index or a count: an integer, never a float C would cut off */
static void not_float(const struct node *e, const char *what)
{
    if (!e->pc || e->in_unsafe || !(is_float(e->type) || untracked(e->type)))
        return;
    error_node(e, "%s is an integer", what);
    diag_label("this is %s", type_pc(e->type));
    diag_help("make it one first: saturate(size_t, x) clamps x, 0 when it is below 0");
}

/* saturate(T, x): x cut off towards 0, or the nearest value T holds, 0 for
 * a NaN. A value just below T's least (or above its greatest) is cut off
 * to it, so the limits themselves are compared with */
static struct type *saturate_builtin(struct node *e)
{
    struct type *t = e->type, *a = expr(e->a);
    double min, past;
    if (!e->pc)
        return t;
    if (t->atomic || !int_limits(t, &min, &past)) {
        error_node(e, "saturate() to %s", type_pc(t));
        diag_label("it makes an integer of 8 to 64 bits");
        return t;
    }
    if (!is_float(a) || strstr(a->spelling, "_Complex")) {
        error_node(e->a, "saturate() takes a float or a double");
        diag_label("this is %s", type_pc(a));
        return t;
    }
    if (!fn) {
        error_node(e, "saturate() outside a function");
        diag_label("a global's value is a constant");
        diag_help("write the number itself");
        return t;
    }
    const char *tc = type_c(type_unqual(t), NULL), *last = limit_text(past);
    /* past - 1 as an integer constant, and min */
    const char *most = past > TWO63 ? "18446744073709551615UL" : past == TWO63 ? "9223372036854775807L" :
                       fmt("%lldL", (long long)past - 1);
    const char *least = min <= -TWO63 ? "(-9223372036854775807L - 1)" : fmt("(%lldL)", (long long)min);
    int k = ++ntemp;
    edit_skip_pieces(e->first, e->last, pieces(
        piece_text(fmt("({ %s pc_f%d = (", type_c(type_unqual(a), NULL), k)), piece_range(e->a->pf, e->a->pl),
        piece_text(fmt("); (%s)(pc_f%d >= %s.0 ? pc_f%d < %s ? (%s)pc_f%d : (%s)%s : ", tc, k,
                       min <= -TWO63 ? "-9223372036854775808" : fmt("%lld", (long long)min), k, last, tc, k, tc, most)),
        piece_text(min < 0 ? fmt("pc_f%d < 0 ? (%s)%s : (%s)0); })", k, tc, least, tc) : fmt("(%s)0); })", tc)), NULL));
    return t;
}

/* what the condition c says when it is truth: `x < y` (`y > x`, and when
 * false `x >= y`, `y <= x`) is the check of index x against y, a slice's
 * len(s) or a constant (then x unsigned: -1 < 16 holds); && and || when
 * all of them hold, ! turned. Nothing when the whole condition changes a
 * variable it reads. */
static void cond_facts(struct node *c, bool truth, struct node *whole)
{
    if (!c)
        return;
    if (c->kind == N_UNARY && !strcmp(c->op, "!")) {
        cond_facts(c->a, !truth, whole);
        return;
    }
    if (c->kind != N_BINARY)
        return;
    if (!strcmp(c->op, truth ? "&&" : "||")) {
        cond_facts(c->a, truth, whole);
        cond_facts(c->b, truth, whole);
        return;
    }
    if (is_float(c->a->type) || is_float(c->b->type)) {
        float_facts(c, truth, whole);
        return;
    }
    struct node *x, *y;
    if ((truth && !strcmp(c->op, "<")) || (!truth && !strcmp(c->op, ">="))) {
        x = c->a;
        y = c->b;
    } else if ((truth && !strcmp(c->op, ">")) || (!truth && !strcmp(c->op, "<="))) {
        x = c->b;
        y = c->a;
    } else {
        return;
    }
    struct made m = { 0 };
    const char *k = index_key(x, &m);
    if (!k)
        return;
    if (y->kind == N_LEN && is_local_var(y->a) && !y->a->sym->addr_taken && m.ndeps < 8) {
        m.deps[m.ndeps++] = y->a->sym;
        m.slice = true;
        m.key = fmt("s%p[%s]", (void *)y->a->sym, k);
    } else {
        /* x < N compares in x's promoted type: x must be unsigned as C has
         * it, a variable or a cast (pecc's types of + - ~ are not C's
         * promotions: c - 1 of an unsigned char is the int -1) */
        long n = const_value(y);
        bool unsigned_x = (x->kind == N_IDENT || x->kind == N_CAST) && narrow_int(x->type) &&
                          x->type->is_unsigned;
        if (n < 0 || !unsigned_x)
            return;
        m.n = n;
        m.key = fmt("a[%s]", k);
    }
    if (!deps_changed(whole, &m))
        add_known(&m);
}

/* whether control can go on after s (not when it ends in return, break,
 * continue or goto) */
static bool completes(const struct node *s)
{
    if (!s)
        return true;
    switch (s->kind) {
    case N_RETURN:
    case N_BREAK:
    case N_CONTINUE:
    case N_GOTO:
        return false;
    case N_BLOCK:
        return !s->nlist || completes(s->list[s->nlist - 1]);
    case N_UNSAFE:
        return completes(s->a);
    case N_IF:
        return !s->c || completes(s->b) || completes(s->c);
    }
    return true;
}

/* a full expression x checked (expr, or cond for a condition) */
static void full_expr(struct node *x, bool is_cond, bool hoist, bool learn)
{
    if (!x)
        return;
    int start = full_start();
    bool pushed = nfulls < 32;
    if (pushed)
        fulls[nfulls++] = x;
    else
        known_off++;
    if (is_cond)
        cond(x);
    else
        expr(x);
    if (pushed)
        nfulls--;
    else
        known_off--;
    full_end(x, start, hoist, learn);
}

static void note_made(struct made *m)
{
    m->uncond = cond_ctx == 0;
    if (nmade < 128)
        made[nmade++] = *m;
}

/* --- printf-style calls (PERSONALC.md 4.10) ----------------------------------------
 * A safe declaration with format(printf, N, M): the format is a string
 * literal, each conversion takes an argument of its type (as the C
 * function reads it, after C's promotions), %n is refused, and %s takes a
 * slice, an array or a string of char, given as %.*s with its length (no
 * NUL needed; at most INT_MAX characters). */

/* one character of the format as written: its token and its offset there */
struct fchar {
    char c;                     /* 1: an escape that is not '%' */
    int tok, off;
};

/* an argument's kind for a conversion: 'i' an integer of `bits` after
 * promotion, 'd' double, 'L' long double, 'p' a pointer, 's' characters
 * (a slice, an array or a string of char), 0 anything else */
static char fmt_kind(const struct node *a, int *bits)
{
    const struct type *t = a->type;
    *bits = 0;
    if (!t)
        return 0;
    if (a->kind == N_STR)
        return 's';
    if ((t->kind == TY_SLICE || t->kind == TY_ARRAY) && t->base && t->base->kind == TY_INT &&
        t->base->spelling && strstr(t->base->spelling, "char"))
        return 's';
    if (t->kind == TY_INT || t->kind == TY_BOOL || t->kind == TY_ENUM) {
        if (t->spelling && strstr(t->spelling, "128"))
            return 0;
        *bits = promoted_bits(t);
        return 'i';
    }
    if (t->kind == TY_FLOAT)
        return t->spelling && strstr(t->spelling, "long double") ? 'L' :
               t->spelling && strstr(t->spelling, "_Complex") ? 0 : 'd';
    if (t->kind == TY_PTR && t->base && t->base->kind != TY_FUNC)
        return 'p';
    return 0;
}

static const char *fmt_kind_name(char k, int bits)
{
    return k == 'i' ? (bits == 64 ? "a 64-bit integer (long, size_t, uint64_t)" : "an int (or narrower)") :
           k == 'd' ? "a double (or float)" : k == 'L' ? "a long double" : k == 'p' ? "a pointer" :
           k == 's' ? "characters (a Slice<char>, a char array or a string)" : "a value of another type";
}

/* %s's argument as C takes it: the precision, then the pointer
 * (PC_PS(p, n)); hoist: a slice it cannot read twice, made once first */
static void fmt_chars(struct node *call_e, struct node *a, bool *hoist)
{
    struct node *u = unparen(a);
    a->lent = true;
    if (a->kind == N_STR) {
        edit_skip_pieces(a->pf, a->pl, pieces(piece_text("PC_PS("), piece_range(a->pf, a->pl),
                                              piece_text(", sizeof("), piece_range(a->pf, a->pl),
                                              piece_text(") - 1)"), NULL));
    } else if (a->type->kind == TY_ARRAY && pure(a)) {
        edit_skip_pieces(a->pf, a->pl, pieces(piece_text("PC_PS("), piece_range(a->pf, a->pl),
                                              piece_text(", PC_COUNT("), piece_range(a->pf, a->pl),
                                              piece_text("))"), NULL));
    } else if (split_param(u)) {
        edit_skip(a->pf, a->pl, fmt("PC_PS(pc_p_%s, pc_n_%s)", u->name, u->name));
    } else if (a->type->kind == TY_SLICE && pure(a)) {
        edit_skip_pieces(a->pf, a->pl, pieces(piece_text("PC_PS(("), piece_range(a->pf, a->pl),
                                              piece_text(").ptr, ("), piece_range(a->pf, a->pl),
                                              piece_text(").len)"), NULL));
    } else {
        int n = ++ntemp;
        const char *ty;
        of_temporary(a, "the argument");      /* read by a statement before the call */
        if (a->type->kind == TY_SLICE) {
            slice_use(a->type, fn ? fn->first : a->first);
            ty = slice_name(a->type);
            edit_pre_pieces(call_e->first, pieces(piece_text(fmt("%s pc_h%d = ", ty, n)),
                                                  piece_range(a->pf, a->pl), piece_text("; "), NULL));
            edit_skip(a->pf, a->pl, fmt("PC_PS(pc_h%d.ptr, pc_h%d.len)", n, n));
        } else {
            /* an array reached through an expression with side effects */
            edit_pre_pieces(call_e->first, pieces(piece_text(fmt("__typeof__(&*(")),
                                                  piece_range(a->pf, a->pl),
                                                  piece_text(fmt(")) pc_h%d = (", n)), piece_range(a->pf, a->pl),
                                                  piece_text(fmt("); pc_size pc_n%d = sizeof(", n)),
                                                  piece_range(a->pf, a->pl),
                                                  piece_text(fmt(") / sizeof *pc_h%d; ", n)), NULL));
            edit_skip(a->pf, a->pl, fmt("PC_PS(pc_h%d, pc_n%d)", n, n));
        }
        *hoist = true;
    }
}

/* the format's characters as written, escapes kept apart; false when one
 * cannot be read (a wide string, a '%' written as an escape) */
static bool fmt_chars_of(const struct node *s, struct fchar *out, int *n)
{
    *n = 0;
    for (int t = s->first; t <= s->last; t++) {
        const char *x = toks[t].text;
        if (toks[t].kind != T_STR)
            continue;
        if (x[0] != '"') {
            error_at(&toks[t], "a printf format is a plain string literal");
            diag_label("a wide or Unicode string");
            return false;
        }
        size_t l = strlen(x);
        for (size_t i = 1; i + 1 < l; i++) {
            if (x[i] == '\\') {
                size_t j = i + 1;
                unsigned v = 0;
                bool num = false;
                if (x[j] == 'x') {
                    num = true;
                    for (j++; isxdigit((unsigned char)x[j]); j++)
                        v = v * 16 + (unsigned)(isdigit((unsigned char)x[j]) ? x[j] - '0' : (x[j] | 32) - 'a' + 10);
                    j--;
                } else if (x[j] >= '0' && x[j] <= '7') {
                    num = true;
                    for (int k = 0; k < 3 && x[j] >= '0' && x[j] <= '7'; k++, j++)
                        v = v * 8 + (unsigned)(x[j] - '0');
                    j--;
                }
                if (num && v == '%') {
                    error_at(&toks[t], "a '%%' written as an escape in a printf format");
                    diag_help("write %% as it is");
                    return false;
                }
                out[(*n)++] = (struct fchar){ 1, t, (int)i };
                i = j;
                continue;
            }
            out[(*n)++] = (struct fchar){ x[i], t, (int)i };
        }
    }
    return true;
}

/* the format of call e (f printf-style) and its arguments; true when an
 * argument is made before the call (the call is put in a statement
 * expression) */
static bool check_format(struct node *e, const struct type *f, const char *name)
{
    int fi = f->format - 1;
    if (fi < 0 || fi >= e->nlist || !e->pc || e->in_unsafe)
        return false;
    struct node *fa = e->list[fi];
    if (fa->kind != N_STR) {
        error_node(fa, "the format of %s is not a string literal", name);
        diag_label("its conversions could not be checked against the arguments");
        diag_help("write the format in the call: printf(\"%%s\", s) prints a slice of char");
        return false;
    }
    int nc = 0, ntk = fa->last - fa->first + 1;     /* its strings, one after another */
    for (int t = fa->first; t <= fa->last; t++)
        nc += (int)strlen(toks[t].text);
    struct fchar *fc = xalloc((size_t)nc * sizeof *fc);
    if (!fmt_chars_of(fa, fc, &nc))
        return false;
    int ai = f->nparams;                /* the first argument after the format's parameters */
    bool hoist = false, bad = false;
    /* the tokens of the format with ".*" put before an %s's conversion */
    const char **repl = xalloc((size_t)ntk * sizeof *repl);
    int *ins = xalloc((size_t)ntk * sizeof *ins);
    int nconv = 0;
    for (int i = 0; i < nc && !bad; i++) {
        if (fc[i].c != '%')
            continue;
        int j = i + 1;
        if (j < nc && fc[j].c == '%') {
            i = j;
            continue;
        }
        while (j < nc && strchr("-+ #0", fc[j].c))
            j++;
        bool star_w = false, star_p = false, prec = false;
        if (j < nc && fc[j].c == '*')
            star_w = true, j++;
        else
            while (j < nc && isdigit((unsigned char)fc[j].c))
                j++;
        if (j < nc && fc[j].c == '.') {
            prec = true;
            j++;
            if (j < nc && fc[j].c == '*')
                star_p = true, j++;
            else
                while (j < nc && isdigit((unsigned char)fc[j].c))
                    j++;
        }
        int lm = 0;                     /* 'H' hh, 'h', 'l', 'q' ll, 'j', 'z', 't', 'L' */
        if (j < nc && strchr("hljztLq", fc[j].c)) {
            lm = fc[j].c;
            if ((lm == 'h' || lm == 'l') && j + 1 < nc && fc[j + 1].c == lm)
                lm = lm == 'h' ? 'H' : 'q', j++;
            j++;
        }
        if (j >= nc) {
            error_at(&toks[fa->first], "the format of %s ends in a '%%' without a conversion", name);
            diag_help("write %%%% for a '%%'");
            bad = true;
            break;
        }
        char c = fc[j].c;
        const struct tok *at = &toks[fc[j].tok];
        nconv++;
        if (c == 'n') {
            error_at(at, "%%n in the format of %s", name);
            diag_label("it writes through a pointer the format chooses");
            diag_help("count the characters from the call's result");
            bad = true;
            break;
        }
        if (!isalpha((unsigned char)c)) {
            error_at(at, "a '%%' without a conversion in the format of %s", name);
            diag_help("write %%%% for a '%%'");
            bad = true;
            break;
        }
        if (!strchr("diuoxXcspfFeEgGaA", c)) {
            error_at(at, "'%%%c' is not a conversion %s takes", c, name);
            bad = true;
            break;
        }
        if ((strchr("cps", c) && lm) || (strchr("fFeEgGaA", c) && lm && lm != 'L') ||
            (strchr("diuoxX", c) && lm == 'L')) {
            error_at(at, "a length modifier on %%%c that %s does not take here", c, name);
            diag_help("%s", c == 's' || c == 'c' ? "wide characters are not printed this way"
                                                  : "leave the modifier out, or give an argument of its type");
            bad = true;
            break;
        }
        if (c == 's' && prec) {
            error_at(at, "a precision on %%s in the format of %s", name);
            diag_label("the argument's length is the precision");
            diag_help("pass subslice(s, 0, n) to print part of it");
            bad = true;
            break;
        }
        /* the arguments this conversion takes: '*' ones (an int), then its own */
        for (int k = 0; k < (int)star_w + (int)star_p && !bad; k++, ai++) {
            int bits;
            if (ai >= e->nlist) {
                error_at(at, "the format of %s wants more arguments than the call has", name);
                bad = true;
            } else if (fmt_kind(e->list[ai], &bits) != 'i' || bits != 32) {
                error_node(e->list[ai], "a '*' in the format of %s takes an int", name);
                diag_label("this is %s", type_pc(e->list[ai]->type));
                bad = true;
            }
        }
        if (bad)
            break;
        if (ai >= e->nlist) {
            error_at(at, "the format of %s wants more arguments than the call has", name);
            diag_label("this conversion has none");
            bad = true;
            break;
        }
        struct node *a = e->list[ai++];
        int bits;
        char k = fmt_kind(a, &bits);
        char want = strchr("diuoxXc", c) ? 'i' : strchr("fFeEgGaA", c) ? (lm == 'L' ? 'L' : 'd') :
                    c == 'p' ? 'p' : 's';
        int wbits = want != 'i' ? 0 : strchr("ljztq", lm ? lm : ' ') && lm ? 64 : 32;
        if (k != want || (want == 'i' && bits != wbits)) {
            error_node(a, "%%%s%c in the format of %s takes %s", lm == 'H' ? "hh" : lm == 'q' ? "ll" :
                       lm ? (char[]){ (char)lm, 0 } : "", c, name, fmt_kind_name(want, wbits));
            diag_label("this is %s", type_pc(a->type));
            if (want == 'i' && k == 'i')
                diag_help("%s", wbits == 64 ? "use %d (or %u, %x) for an int, or cast it to long"
                                            : "use %ld (or %lu, %lx, %zu) for it, or cast it");
            bad = true;
            break;
        }
        if (c == 's') {
            /* %s of characters that need not end in a NUL: %.*s */
            int t = fc[j].tok, off = fc[j].off;
            int rt = t - fa->first;
            const char *cur = repl[rt] ? repl[rt] : toks[t].text;
            /* each ".*" put earlier in this token moved the rest by 2 */
            int pos = off + 2 * ins[rt]++;
            repl[rt] = fmt("%.*s.*%s", pos, cur, cur + pos);
            fmt_chars(e, a, &hoist);
        }
        i = j;
    }
    if (!bad && ai < e->nlist) {
        error_node(e->list[ai], "an argument the format of %s has no conversion for", name);
        diag_label("argument %d; the format has %d conversion%s", ai + 1, nconv, nconv == 1 ? "" : "s");
        bad = true;
    }
    if (!bad)
        for (int t = fa->first; t <= fa->last; t++)
            if (repl[t - fa->first])
                edit_replace(t, repl[t - fa->first]);
    return hoist;
}

static struct type *call(struct node *e)
{
    struct node *callee = e->a;
    struct type *ct = NULL;
    if (callee->kind == N_IDENT && !callee->sym) {
        /* (not __builtin_unreachable: a compiler drops the checks before it) */
        static const char *ok[] = {"__builtin_expect", "__builtin_constant_p", "__builtin_trap", NULL};
        bool fine = false;
        for (int i = 0; ok[i]; i++)
            if (!strcmp(callee->name, ok[i]))
                fine = true;
        if (strncmp(callee->name, "__builtin_", 10) && e->pc) {
            error_at(&toks[callee->first], "'%s' is not declared", callee->name);
            diag_label("not declared before this call");
            diag_help("declare it before this line, or #include the header that declares it");
        } else if (!fine)
            need_unsafe(e, fmt("calling %s", callee->name), "a compiler built-in: not checked", NULL);
        callee->type = type_new(TY_UNKNOWN);
        /* a built-in may not evaluate its arguments (__builtin_constant_p):
         * a check in them is not one made */
        cond_ctx++;
        for (int i = 0; i < e->nlist; i++)
            expr(e->list[i]);
        cond_ctx--;
        return fine && callee->name[10] != 't' ? t_long : type_new(TY_UNKNOWN);
    }
    ct = expr(callee);
    struct type *f = type_func_of(ct);
    if (!f) {
        unfollowed(callee, "called");
        for (int i = 0; i < e->nlist; i++) {
            expr(e->list[i]);
            sync_copy(e->list[i]);
        }
        return type_new(TY_UNKNOWN);
    }
    if (ct->kind == TY_PTR)
        need_nonnull(callee);
    struct node *uc = unparen(callee);
    bool by_name = uc->kind == N_IDENT && uc->sym && uc->sym->kind == S_FUNC;
    if (!by_name && f->safe && e->pc && !e->in_unsafe) {
        /* a function pointer of a type written in Personal C holds a safe
         * function of that type (convert1: only one is given it outside
         * unsafe { }), or NULL: a NULL one stops the program (4.7) */
        const char *stop = fmt(" ? (void)0 : pc_stop(%s, \"call through a NULL function pointer\")",
                               where(callee->first));
        if (pure(callee)) {
            edit_pre_pieces(callee->pf, pieces(piece_text("(("), piece_range(callee->pf, callee->pl),
                                               piece_text(fmt(")%s), ", stop)), NULL));
            edit_pre(callee->pf, "(");
            edit_post(callee->pl, ")");
        } else {
            int n = ++ntemp;
            edit_pre(callee->pf, fmt("({ __typeof__(%s(", ct->kind == TY_FUNC ? "&" : ""));
            edit_post(callee->pl, fmt(")) pc_fn%d = %s(", n, ct->kind == TY_FUNC ? "&" : ""));
            edit_post_range(callee->pl, callee->pf, callee->pl);
            edit_post(callee->pl, fmt("); pc_fn%d%s; pc_fn%d; })", n, stop, n));
        }
    }
    if (!by_name && !f->safe && e->pc && !e->in_unsafe) {
        need_unsafe(callee, fmt("calling through %s", expr_text(callee)),
                    "a function pointer of a C type: what it points at is not checked",
                    "call through it inside unsafe { }, or give it a type written in Personal C");
    } else if (!f->safe && e->pc && !e->in_unsafe) {
        const char *n = callee->kind == N_IDENT ? callee->name : "this function";
        error_at(&toks[callee->first], "calling %s outside unsafe { }", n);
        diag_label("%s is plain C, not declared safe", n);
        if (callee->kind == N_IDENT && callee->sym)
            note_at(&toks[callee->sym->tok], "%s is declared here, as plain C", n);
        if (!strcmp(n, "malloc") || !strcmp(n, "calloc") || !strcmp(n, "realloc"))
            diag_help("allocate with alloc(T) or alloc_slice(T, n): what they make is owned, "
                      "and released for you");
        else if (!strcmp(n, "free"))
            diag_help("an owned value is released at the end of its scope, or earlier with "
                      "release(x); nothing else frees it");
        else
            diag_help("call it inside unsafe { }, or declare it in a .ph with `safe` and a "
                      "Personal C signature");
    }
    if (f->oldstyle && e->nlist && e->pc && !e->in_unsafe) {
        error_node(e, "arguments to %s, declared without its parameters", expr_text(callee));
        diag_label("what it takes is not known");
        diag_help("declare it with its parameters: f(void) when there are none");
    }
    const char *hoist = "";
    for (int i = 0; i < e->nlist; i++) {
        struct node *a = e->list[i];
        expr(a);
        if (i >= f->nparams) {
            sync_copy(a);           /* through ... too */
            unkept(a);
        }
        if (i < f->nparams && f->format == i + 1 && a->kind == N_STR)
            continue;               /* the format: check_format's */
        if (i < f->nparams && f->format == i + 1) {
            continue;               /* not a string literal: check_format says so */
        }
        if (i < f->nparams) {
            struct type *pt = f->params[i].type;
            const char *what = f->params[i].name ? fmt("parameter '%s'", f->params[i].name)
                                                 : fmt("parameter %d", i + 1);
            if (convert(pt, a, CV_ARG, what) && pt->kind == TY_SLICE) {
                /* a slice argument it cannot name twice: evaluated once, before the call */
                int n = ++ntemp;
                of_temporary(a, what);
                struct piece *p = pieces(piece_text(fmt("%s pc_h%d = ", slice_name(a->type), n)),
                                         piece_range(a->pf, a->pl), piece_text("; "), NULL);
                hoist = "x";
                edit_skip(a->pf, a->pl, fmt("pc_h%d.ptr, pc_h%d.len", n, n));
                edit_pre_pieces(e->first, p);
            }
        }
    }
    if (f->format && check_format(e, f, uc->kind == N_IDENT ? uc->name : "this function"))
        hoist = "x";
    if (*hoist) {
        edit_pre(e->first, "({ ");
        edit_post(e->last, "; })");
    }
    return f->base;
}

/* --- copy(to, from) (PERSONALC.md 4.4) -------------------------------------------------
 * from's elements to the start of to; from longer than to stops the
 * program. One value is never lent twice to one call when once is borrow
 * mut (flow.c checks copy's two slices as a call's arguments), yet
 * memmove, not memcpy: a function given a global as borrow mut may read
 * the global itself, which the rule does not see. */

/* a copy() argument written by its parts (no slice struct made): a slice
 * or an array, or subslice() of one, all of it read twice (pure); not a
 * string (its length is not its array's) */
static bool copy_direct(const struct node *x)
{
    const struct node *b = x->kind == N_SUBSLICE ? x->a : x;
    if (!b->type || (b->type->kind != TY_SLICE && b->type->kind != TY_ARRAY) || b->kind == N_STR)
        return false;
    return pure(b) && (x->kind != N_SUBSLICE || (pure(x->b) && pure(x->c)));
}

/* its pointer and its length as C text pieces */
static struct piece *copy_ptr(const struct node *x)
{
    if (x->kind != N_SUBSLICE)
        return whole_part(x, x->type->kind == TY_ARRAY, "ptr");
    return pieces(piece_text("("), whole_part(x->a, x->a->type->kind == TY_ARRAY, "ptr"), piece_text(" + ("),
                  piece_range(x->b->pf, x->b->pl), piece_text("))"), NULL);
}

static struct piece *copy_len(const struct node *x)
{
    if (x->kind != N_SUBSLICE)
        return whole_part(x, x->type->kind == TY_ARRAY, "len");
    return pieces(piece_text("(pc_size)("), piece_range(x->c->pf, x->c->pl), piece_text(")"), NULL);
}

/* a subslice()'s own check, "check ? (void)0 : fail, " (none from a whole) */
static struct piece *copy_sub_check(const struct node *x)
{
    if (x->kind != N_SUBSLICE)
        return piece_text("");
    /* from 0, or 0 long: no `0 <= ...`, which a C compiler warns is always true */
    bool arr = x->a->type->kind == TY_ARRAY, zero = const_value(x->b) == 0, empty = const_value(x->c) == 0;
    if (zero && empty)
        return piece_text("");
    return pieces(
        zero ? piece_text("") : pieces(piece_text("(pc_size)("), piece_range(x->b->pf, x->b->pl),
                                       piece_text(") <= "), whole_part(x->a, arr, "len"), NULL),
        zero || empty ? piece_text("") : piece_text(" && "),
        empty ? piece_text("") : pieces(piece_text("(pc_size)("), piece_range(x->c->pf, x->c->pl), piece_text(") <= "),
                                        whole_part(x->a, arr, "len"), piece_text(" - (pc_size)("),
                                        piece_range(x->b->pf, x->b->pl), piece_text(")"), NULL),
        piece_text(fmt(" ? (void)0 : pc_fail(%s, \"subslice out of range\", (pc_size)(", where(x->first))),
        piece_range(x->b->pf, x->b->pl), piece_text(") + (pc_size)("), piece_range(x->c->pf, x->c->pl),
        piece_text("), "), whole_part(x->a, arr, "len"), piece_text("), "), NULL);
}

/* the tokens of a range as one string, to compare two */
static const char *range_text(int first, int last)
{
    const char *s = "";
    for (int i = first; i <= last; i++)
        s = fmt("%s %s", s, toks[i].text);
    return s;
}

/* --- compare(a, b), find(s, v) (PERSONALC.md 4.4) -----------------------------------
 * compare: two slices, arrays or strings of the same byte elements,
 * memcmp's order and then the shorter first: <0, 0 or >0
 * (pc_compare). find: the index of the first element of s equal to v, or
 * len(s) when there is none (PC_FIND, a loop in line); s's elements
 * integers. Each slice is passed as a call's (its pointer and length). */
static const struct type *seq_elem(const struct node *x)
{
    const struct type *t = x->type;
    if (x->kind == N_STR)
        return t_cchar;
    if (t && (t->kind == TY_SLICE || t->kind == TY_ARRAY) && t->base)
        return t->base;
    return NULL;
}

static struct type *search_builtin(struct node *e)
{
    bool cmp = e->name == K_compare;
    struct node *a = e->list[0], *b = e->list[1];
    expr(a);
    expr(b);
    struct type *r = cmp ? t_int : t_size;
    if (!e->pc)
        return r;
    const char *fn = cmp ? "compare()" : "find()";
    const struct type *ea = seq_elem(a), *eb = cmp ? seq_elem(b) : NULL;
    bool bytes = ea && ea->kind == TY_INT && ea->spelling && strstr(ea->spelling, "char");
    if (!ea || (cmp && !bytes) || (!cmp && ea->kind != TY_INT && ea->kind != TY_ENUM && ea->kind != TY_BOOL)) {
        error_node(a, "%s takes %s", fn, cmp ? "slices, arrays or strings of bytes (char, uint8_t)"
                                             : "a slice, an array or a string of integers");
        diag_label("this is %s", type_pc(a->type));
        return r;
    }
    if (cmp && (!eb || !type_same(ea, eb))) {
        error_node(b, "compare() takes two of the same elements");
        diag_label("this is %s, the first %s", type_pc(b->type), type_pc(a->type));
        return r;
    }
    if (!cmp && (!b->type || (b->type->kind != TY_INT && b->type->kind != TY_ENUM && b->type->kind != TY_BOOL))) {
        error_node(b, "find() looks for an integer");
        diag_label("this is %s", type_pc(b->type));
        return r;
    }
    struct type *st = type_new(TY_SLICE);
    st->base = read_only((struct type *)ea);
    st->own = OWN_BORROW;
    bool hoist = false;
    for (int i = 0; i < (cmp ? 2 : 1); i++) {
        struct node *x = e->list[i];
        if (convert(st, x, CV_ARG, fmt("%s's %s argument", fn, i ? "second" : "first"))) {
            int n = ++ntemp;
            of_temporary(x, fmt("%s's argument", fn));
            edit_pre_pieces(e->first, pieces(piece_text(fmt("%s pc_h%d = ", slice_name(x->type), n)),
                                             piece_range(x->pf, x->pl), piece_text("; "), NULL));
            edit_skip(x->pf, x->pl, fmt("pc_h%d.ptr, pc_h%d.len", n, n));
            hoist = true;
        }
    }
    edit_replace(e->first, cmp ? "pc_compare" : "PC_FIND");
    if (hoist) {
        edit_pre(e->first, "({ ");
        edit_post(e->last, "; })");
    }
    return r;
}

static void copy_lower(struct node *e)
{
    struct node *to = e->list[0], *from = e->list[1];
    struct type *a = expr(to);
    expr(from);
    if (!a || (a->kind != TY_SLICE && a->kind != TY_ARRAY) || !a->base) {
        error_node(to, "copy() into %s", type_pc(a));
        diag_label("only a slice or an array is copied into");
        return;
    }
    /* bytes copied: elements that own something would have two owners
     * (and what the target owned would leak); rows of arrays are copied
     * row by row */
    if (type_owns(a->base) || type_drops(a->base)) {
        error_node(e, "copy() of %s: its elements own something", type_pc(a));
        diag_label("copied as bytes they would have two owners");
        diag_help("move the elements one by one");
        return;
    }
    /* atomics, locks: memmove's bytes would race with another thread's
     * built-ins, or with the thread that holds the lock */
    struct type *fb = from->type && (from->type->kind == TY_SLICE || from->type->kind == TY_ARRAY) ?
                      from->type->base : NULL;
    const char *held = type_sync_held(a->base) ? type_sync_held(a->base) : type_sync_held(fb);
    if (held && held[3] == 'a') {
        error_node(e, "copy() of %s: its elements hold atomics", type_pc(type_holds_atomic(a->base) ? a : from->type));
        diag_label("copied as bytes they would be read and written without the built-ins");
        diag_help("copy the elements one by one, each atomic with load() and store()");
        return;
    }
    if (held) {
        error_node(e, "copy() of %s: its elements hold %s", type_pc(type_sync_held(a->base) ? a : from->type), held);
        diag_label("copied as bytes, a lock would be copied with what it guards");
        diag_help("copy the values one by one, each under its lock");
        return;
    }
    if (a->base->kind == TY_ARRAY) {
        error_node(e, "copy() of %s, an array of arrays", type_pc(a));
        diag_help("copy its rows one by one");
        return;
    }
    struct type *ts = type_new(TY_SLICE), *fs = type_new(TY_SLICE);
    ts->base = type_unqual(a->base);
    ts->own = OWN_BORROW_MUT;
    fs->base = type_copy(ts->base);
    fs->base->is_const = true;
    fs->own = OWN_BORROW;
    convert(ts, to, CV_VALUE, "copy()'s target");
    convert(fs, from, CV_VALUE, "copy()'s source");
    slice_use(ts, fn ? fn->first : e->first);
    slice_use(fs, fn ? fn->first : e->first);
    if (copy_direct(to) && copy_direct(from)) {
        /* by the parts: the subslices' checks, the lengths', one memmove (no
         * struct, which pecc keeps in memory); lengths written alike are
         * not compared (a C compiler warns x <= x is always true) */
        bool same = (to->kind == N_SUBSLICE && from->kind == N_SUBSLICE &&
                     !strcmp(range_text(to->c->pf, to->c->pl), range_text(from->c->pf, from->c->pl))) ||
                    (from->kind == N_SUBSLICE && const_value(from->c) == 0);
        edit_skip_pieces(e->first, e->last, pieces(
            piece_text("("), copy_sub_check(to), copy_sub_check(from),
            same ? piece_text("") : pieces(copy_len(from), piece_text(" <= "), copy_len(to),
                                           piece_text(fmt(" ? (void)0 : pc_fail(%s, \"copy() longer than its "
                                                          "target\", ", where(e->first))),
                                           copy_len(from), piece_text(", "), copy_len(to), piece_text("), "), NULL),
            copy_len(from), piece_text(" != 0 ? (void)memmove("), copy_ptr(to), piece_text(", "), copy_ptr(from),
            piece_text(", "), copy_len(from), piece_text(" * sizeof *"), copy_ptr(to), piece_text(") : (void)0)"),
            NULL));
        return;
    }
    /* ({ T pc_tN = to; F pc_sN = from; check; memmove }) */
    int k = ++ntemp;
    edit_replace(e->first, fmt("({ %s pc_t%d = ", slice_name(ts), k));
    edit_replace(e->first + 1, "");
    edit_replace(to->pl + 1, fmt("; %s pc_s%d = ", slice_name(fs), k));
    edit_replace(e->last, fmt("; pc_s%d.len <= pc_t%d.len ? (void)0 : pc_fail(%s, \"copy() longer than "
                              "its target\", pc_s%d.len, pc_t%d.len); pc_s%d.len ? (void)memmove(pc_t%d.ptr, "
                              "pc_s%d.ptr, pc_s%d.len * sizeof *pc_t%d.ptr) : (void)0; })",
                              k, k, where(e->first), k, k, k, k, k, k, k));
}

/* --- Atomic<T> (PERSONALC.md 5.4) ---------------------------------------------------------
 * A plain T in C, used only through the built-ins, each the compiler's
 * generic __atomic_* (gcc and pecc both have them), sequentially consistent:
 * not _Atomic T, which pecc reads as a qualifier only (x++ on it is a load
 * and a store). Anything else that would use it (reading it by name, an
 * operator, assignment, &) is refused with the built-in that does it. */

/* an expression as written, for messages: its tokens and their spaces */
const char *expr_text(const struct node *e)
{
    const char *s = "";
    for (int i = e->first; i <= e->last; i++)
        s = fmt("%s%s%s", s, i > e->first && toks[i].space ? " " : "", toks[i].text);
    return s;
}

/* an atomic as messages name it: Atomic<int>, not const through a borrow */
static const char *atomic_pc(const struct type *t)
{
    return type_pc(type_unqual(t));
}

/* an atomic, a Mutex or a Condvar, or an array of them: every use of it
 * goes through a built-in, so a global or a static one is used in safe
 * code (5.5) */
static bool all_sync(const struct type *t)
{
    while (t && t->kind == TY_ARRAY)
        t = t->base;
    return t && (t->atomic || t->kind == TY_MUTEX || t->kind == TY_COND);
}

/* the atomic a used where an operator or assignment (by: its node) wants a
 * plain value; the built-in that does it named */
static void atomic_misuse(const struct node *a, const struct node *by)
{
    const char *x = expr_text(a), *v = by && by->kind == N_ASSIGN ? expr_text(by->b) : "v";
    if (strlen(v) > 24)
        v = "v";
    const char *fetch = NULL;
    bool is_bool = a->type->kind == TY_BOOL;
    if (by && by->kind == N_ASSIGN) {
        static const char *ops[][2] = {{"+=", "add"}, {"-=", "sub"}, {"&=", "and"}, {"|=", "or"},
                                       {"^=", "xor"}, {NULL, NULL}};
        for (int i = 0; ops[i][0]; i++)
            if (!strcmp(by->op, ops[i][0]))
                fetch = ops[i][1];
        error_node(a, "'%s' is %s: it is not assigned", x, atomic_pc(a->type));
        diag_label("%s here", strcmp(by->op, "=") ? "changed" : "assigned");
        if (!strcmp(by->op, "=")) {
            diag_help("store(%s, %s) stores a value atomically", x, v);
            return;
        }
        if (fetch && !is_bool)
            diag_help("fetch_%s(%s, %s) does it in one atomic step", fetch, x, v);
    } else if (by && by->kind != N_UNARY) {
        bool inc = by->kind == N_POSTINC || by->kind == N_PREINC;
        error_node(a, "'%s' is %s: '%s' on it is not atomic", x, atomic_pc(a->type), inc ? "++" : "--");
        diag_label("changed here");
        if (!is_bool)
            diag_help("fetch_%s(%s, 1) does it in one atomic step", inc ? "add" : "sub", x);
        fetch = "";
    } else if (by) {
        error_node(a, "'%s' is %s: its address is not taken", x, atomic_pc(a->type));
        diag_label("taken here");
        diag_help("use it where it is, with load, store, swap, compare_swap and fetch_add (or "
                  "fetch_sub, fetch_and, fetch_or, fetch_xor); to lend it, lend what holds it");
        return;
    } else {
        error_node(a, "'%s' is %s: it is read only with load()", x, atomic_pc(a->type));
        diag_label("read as a plain value here");
        diag_help("load(%s) reads it atomically", x);
        return;
    }
    if (!fetch || is_bool)
        diag_help("for any other change, retry compare_swap(%s, old, new) with old = load(%s) "
                  "until it gives old", x, x);
}

/* store(a, load(a) + 1): another thread can change a between the two (5.4) */
static struct node *load_of(struct node *n, const char *x)
{
    if (!n)
        return NULL;
    if (n->kind == N_ATOMIC && n->name == K_load && n->nlist == 1 && !strcmp(expr_text(n->list[0]), x))
        return n;
    struct node *kids[] = {n->a, n->b, n->c, n->d};
    for (int i = 0; i < 4; i++) {
        struct node *l = load_of(kids[i], x);
        if (l)
            return l;
    }
    for (int i = 0; i < n->nlist; i++) {
        struct node *l = load_of(n->list[i], x);
        if (l)
            return l;
    }
    return NULL;
}

/* written as a variable, a field or an element */
static bool names_place(const struct node *a)
{
    return a->kind == N_IDENT || a->kind == N_MEMBER || a->kind == N_INDEX ||
           (a->kind == N_UNARY && !strcmp(a->op, "*"));
}

/* an Atomic, a Mutex or a Condvar itself, not one in a value that a call returned: it is gone before a guard
 * of it is */
static bool sync_place(const struct node *a)
{
    return names_place(a) && !temporary_place(a);
}

static struct type *atomic_builtin(struct node *e)
{
    const char *name = e->name;
    bool load = name == K_load, store = name == K_store, swap = name == K_swap,
         cas = name == K_compare_swap, fetch = !load && !store && !swap && !cas;
    int want = load ? 1 : cas ? 3 : 2;
    struct node *a = e->nlist ? e->list[0] : NULL;
    if (a)
        a->atomic_ok = true;
    for (int i = 0; i < e->nlist; i++)
        expr(e->list[i]);
    if (e->nlist != want) {
        error_node(e, "%s() takes %d argument%s, not %d", name, want, want > 1 ? "s" : "", e->nlist);
        diag_help("%s", load ? "load(a) gives a's value" : store ? "store(a, v) stores v in a" :
                        swap ? "swap(a, v) stores v in a and gives the old value" :
                        cas ? "compare_swap(a, expected, v) stores v in a if a was expected, and gives "
                              "the old value" : fmt("%s(a, v) gives a's old value", name));
        return type_new(TY_UNKNOWN);
    }
    struct type *at = a->type;
    if (!at || at->kind == TY_UNKNOWN)
        return type_new(TY_UNKNOWN);
    if (!at->atomic) {
        error_node(a, "%s() of %s, which is not atomic", name, type_pc(at));
        diag_label("not an Atomic<...>");
        if (at->kind == TY_INT || at->kind == TY_BOOL || at->kind == TY_ENUM)
            diag_help("declare it Atomic<%s>", type_c(type_unqual(at), NULL));
        return type_new(TY_UNKNOWN);
    }
    if (!sync_place(a)) {
        error_node(a, "%s() takes the atomic itself", name);
        diag_label("not a variable, or a field or an element of one");
        return type_new(TY_UNKNOWN);
    }
    struct type *t = type_unqual(at);
    t->atomic = false;
    if (fetch && t->kind == TY_BOOL) {
        error_node(e, "%s() of %s", name, atomic_pc(at));
        diag_label("a bool is not computed with");
        diag_help("swap(%s, v) stores v and gives the old value; compare_swap stores it only if "
                  "the old value was the one expected", expr_text(a));
        return t;
    }
    for (int i = 1; i < e->nlist; i++)
        convert(t, e->list[i], CV_VALUE, fmt("%s()'s %s", name, cas && i == 1 ? "expected value" : "value"));
    if (store || swap) {
        const char *x = expr_text(a);
        struct node *l = load_of(nfulls ? fulls[nfulls - 1] : e, x);
        if (l) {
            error_at(&toks[e->first], "'%s' is loaded and %s in one expression", x,
                     store ? "stored" : "swapped");
            diag_label("%s here: another thread can change it after the load", store ? "stored" : "swapped");
            note_at(&toks[l->first], "loaded here");
            diag_help("fetch_add(%s, v) (or fetch_sub, fetch_and, fetch_or, fetch_xor) changes it in "
                      "one step; for any other change, retry compare_swap(%s, old, new) with old = "
                      "load(%s) until it gives old", x, x, x);
        }
    }
    /* T as C names it: it has a name, parse.c lets none be defined inside < > */
    const char *tc = type_c(t, NULL);
    struct piece *ptr = pieces(piece_text(fmt("(%s *)&(", tc)), piece_range(a->pf, a->pl), piece_text(")"), NULL);
    int k = ++ntemp;
    struct piece *tdecl = piece_text(fmt("%s ", tc));
    struct piece *v1 = e->nlist > 1 ? piece_range(e->list[1]->pf, e->list[1]->pl) : NULL;
    struct piece *p;
    if (load)
        p = pieces(piece_text("({ "), tdecl, piece_text(fmt("pc_a%d; __atomic_load(", k)), ptr,
                   piece_text(fmt(", &pc_a%d, PC_SEQ_CST); pc_a%d; })", k, k)), NULL);
    else if (store)
        p = pieces(piece_text("({ "), tdecl, piece_text(fmt("pc_a%d = (", k)), v1,
                   piece_text("); __atomic_store("), ptr, piece_text(fmt(", &pc_a%d, PC_SEQ_CST); })", k)), NULL);
    else if (swap)
        p = pieces(piece_text("({ "), tdecl, piece_text(fmt("pc_a%d = (", k)), v1,
                   piece_text(fmt("), pc_b%d; __atomic_exchange(", k)), ptr,
                   piece_text(fmt(", &pc_a%d, &pc_b%d, PC_SEQ_CST); pc_b%d; })", k, k, k)), NULL);
    else if (cas)
        p = pieces(piece_text("({ "), tdecl, piece_text(fmt("pc_a%d = (", k)), v1,
                   piece_text(fmt("), pc_b%d = (", k)), piece_range(e->list[2]->pf, e->list[2]->pl),
                   piece_text("); __atomic_compare_exchange("), ptr,
                   piece_text(fmt(", &pc_a%d, &pc_b%d, 0, PC_SEQ_CST, PC_SEQ_CST); pc_a%d; })", k, k, k)), NULL);
    else
        p = pieces(piece_text(fmt("__atomic_%s(", name)), ptr, piece_text(", "), v1,
                   piece_text(", PC_SEQ_CST)"), NULL);
    edit_skip_pieces(e->first, e->last, p);
    return store ? t_void : t;
}

/* --- Mutex<T>, LockGuard<T>, Condvar (PERSONALC.md 5.3) ------------------------------------
 * lock(m) is NAME_lock((NAME *)&(m)) (NAME the Mutex's pc_mutex_T, m's
 * const cast away: a lock is taken through a read-only borrow too), and is
 * only what a LockGuard variable is given; the guard is a borrow mut T *
 * whose cleanup, NAME_unlock, lets go of the lock, as unlock(g) does
 * early. wait, signal and broadcast are the run time's pc_cond_*. A Mutex
 * and a Condvar are used where they are, never as values. */

static struct node *guard_init;     /* the lock() a LockGuard variable is given */

static bool is_guard_var(const struct node *a)
{
    return is_local_var(a) && a->type && a->type->guard;
}

/* the Mutex a guard variable's lock() took: its C name */
static const char *guard_mutex(const struct node *g)
{
    struct node *l = g->sym->guard_lock;
    if (l && l->nlist == 1 && l->list[0]->type && l->list[0]->type->kind == TY_MUTEX)
        return l->list[0]->type->spelling;
    return mutex_name(g->type->base);
}

/* a Mutex or a Condvar used as a value, or assigned (by) */
static void sync_misuse(const struct node *a, const struct node *by)
{
    const char *x = expr_text(a);
    /* how it is lent: &m, or p for *p */
    const char *lend = a->kind == N_UNARY ? expr_text(a->a) : fmt("&%s", x);
    bool m = a->type->kind == TY_MUTEX;
    if (by) {
        error_node(a, "'%s' is %s: it is not assigned", x, atomic_pc(a->type));
        diag_label("assigned here");
        diag_help("%s is not copied, its lock with it; %s", m ? "a Mutex" : "a Condvar",
                  m ? fmt("change its value under LockGuard<%s> g = lock(%s)", type_pc(a->type->base), x)
                    : "keep one Condvar and lend it");
        return;
    }
    error_node(a, "'%s' is %s: it is used only through %s", x, atomic_pc(a->type),
               m ? "lock()" : "wait(), signal() and broadcast()");
    diag_label("used as a value here");
    if (m)
        diag_help("LockGuard<%s> g = lock(%s) gives its value; to lend the Mutex, lend %s or what "
                  "holds it", type_pc(a->type->base), x, lend);
    else
        diag_help("wait(%s, g), signal(%s) and broadcast(%s) use it where it is; to lend it, lend "
                  "%s or what holds it", x, x, x, lend);
}

static struct type *sync_builtin(struct node *e)
{
    const char *name = e->name;
    bool lock = name == K_lock, unlock = name == K_unlock, wait = name == K_wait, join = name == K_join;
    int want = wait ? 2 : 1;
    struct node *a = e->nlist ? e->list[0] : NULL;
    if (a && !unlock && !join)
        a->atomic_ok = true;            /* the Mutex or the Condvar itself */
    for (int i = 0; i < e->nlist; i++)
        expr(e->list[i]);
    struct type *t = join ? t_int : t_void, *none = lock ? type_new(TY_UNKNOWN) : t;
    sync_use();
    if (e->nlist != want) {
        error_node(e, "%s() takes %d argument%s, not %d", name, want, want > 1 ? "s" : "", e->nlist);
        diag_help("%s", lock ? "lock(m) waits for m's lock and gives a LockGuard" :
                        unlock ? "unlock(g) lets go of the LockGuard g's lock" :
                        wait ? "wait(cv, g) lets go of g's lock until cv is signalled, then takes it again" :
                        join ? "join(t) waits for the thread t and gives its function's value" :
                        fmt("%s(cv) wakes %s waiting on cv", name, name == K_signal ? "one thread" : "every thread"));
        return none;
    }
    struct type *at = a->type;
    if (!at || at->kind == TY_UNKNOWN)
        return none;
    if (unlock || join) {
        if (unlock ? !is_guard_var(a) : !is_local_var(a) || !type_is_thread(at)) {
            error_node(a, "%s() takes %s", name, unlock ? "a LockGuard variable" : "an owned Thread variable");
            diag_label("this is %s", type_pc(at));
            if (join && type_is_thread(at))
                diag_help("move it into a variable, compared with NULL as a Thread may be: owned Option<Thread *> "
                          "t = %s; if (t != NULL) ... join(t)", a->kind == N_MOVE ? expr_text(a) :
                                                                     fmt("move(%s)", expr_text(a)));
            return t;
        }
        if (unlock) {
            edit_skip_pieces(e->first, e->last, pieces(piece_text(fmt("%s_unlock(&", guard_mutex(a))),
                                                       piece_range(a->pf, a->pl), piece_text(")"), NULL));
        } else {
            need_nonnull(a);
            edit_skip_pieces(e->first, e->last, pieces(piece_text("pc_join(PC_TAKE("), piece_range(a->pf, a->pl),
                                                       piece_text("))"), NULL));
        }
        return t;
    }
    int kind = lock ? TY_MUTEX : TY_COND;
    if (at->kind != kind) {
        error_node(a, "%s() of %s, which is not a %s", name, type_pc(at), lock ? "Mutex" : "Condvar");
        diag_label("not a %s", lock ? "Mutex<...>" : "Condvar");
        return none;
    }
    if (!sync_place(a)) {
        error_node(a, "%s() takes the %s itself", name, lock ? "Mutex" : "Condvar");
        diag_label("not a variable, or a field or an element of one");
        return none;
    }
    if (lock) {
        if (e != guard_init && e->pc) {
            error_node(e, "lock() gives a LockGuard, kept in a local variable");
            diag_label("its guard is not kept");
            diag_help("LockGuard<%s> g = lock(%s); the lock is held until g's scope ends, or unlock(g)",
                      type_pc(at->base), expr_text(a));
        }
        mutex_use(at, fn ? fn->first : e->first);
        edit_skip_pieces(e->first, e->last, pieces(piece_text(fmt("%s_lock((%s *)&(", at->spelling, at->spelling)),
                                                   piece_range(a->pf, a->pl), piece_text("))"), NULL));
        struct type *g = type_ptr(at->base);
        g->own = OWN_BORROW_MUT;
        g->guard = true;
        return g;
    }
    if (wait) {
        struct node *g = e->list[1];
        if (!is_guard_var(g)) {
            error_node(g, "wait() takes a LockGuard variable after the Condvar");
            diag_label("this is %s", type_pc(g->type));
            diag_help("wait(cv, g) lets go of g's lock while it sleeps");
            return t;
        }
        edit_skip_pieces(e->first, e->last, pieces(
            piece_text("pc_cond_wait((pc_cond *)&("), piece_range(a->pf, a->pl),
            piece_text(fmt("), PC_LOCK_OF(%s, ", guard_mutex(g))), piece_range(g->pf, g->pl), piece_text("))"), NULL));
    } else {
        edit_skip_pieces(e->first, e->last, pieces(piece_text(fmt("pc_cond_%s((pc_cond *)&(", name)),
                                                   piece_range(a->pf, a->pl), piece_text("))"), NULL));
    }
    return t;
}

/* --- spawn (PERSONALC.md 5.2) -------------------------------------------------------------------
 * spawn(f, x) is ({ T *pc_xN = (x); pc_thread *pc_tN = pc_spawn(pc_thread_f,
 * (void *)pc_xN); if (!pc_tN) release(&pc_xN); pc_tN; }): the run time
 * leaves the argument alone when no thread starts, and it is released then
 * (a shared one by its count); pc_thread_f (emit.c) calls f with the void *
 * pc_spawn gives it. */
static struct type *spawn_builtin(struct node *e)
{
    struct node *f = e->a, *x = e->b;
    struct type *t = type_ptr(type_new(TY_THREAD));
    t->base->spelling = "pc_thread";
    t->own = OWN_OWNED;
    t->optional = true;
    sync_use();
    struct sym *fs = f->kind == N_IDENT ? f->sym : NULL;
    expr(f);
    if (x)
        expr(x);
    if (!fs || fs->kind != S_FUNC) {
        error_node(f, "spawn() starts a function named directly");
        diag_label("%s", type_is_func_ptr(f->type) ? "a function pointer" : "not a function's name");
        diag_help("give spawn() the name of a safe function: a function pointer may point at any "
                  "function, which is not checked");
        return t;
    }
    struct type *ft = fs->type;
    if (!ft->safe) {
        error_node(f, "'%s' is plain C, not declared safe", fs->name);
        diag_label("spawn() starts only a safe function");
        note_at(&toks[fs->tok], "'%s' is declared here, as plain C", fs->name);
        diag_help("define it in a .pc, or declare it in a .ph with `safe` and a Personal C signature");
        return t;
    }
    /* the forms: int f(void), int f(owned T *x) and int f(shared T *x) */
    struct type *r = ft->base, *p = ft->nparams == 1 ? ft->params[0].type : NULL;
    bool ret_int = r->kind == TY_INT && !r->atomic && r->spelling && !strcmp(r->spelling, "int");
    bool none = ft->nparams == 0 && !ft->variadic;
    bool owned = p && !ft->variadic && p->kind == TY_PTR && (p->own == OWN_OWNED || p->own == OWN_SHARED) &&
                 !p->optional;
    bool shared = owned && p->own == OWN_SHARED;
    struct thread_why why;
    if (!ret_int || (!none && !owned)) {
        error_node(f, "'%s' is not a thread's function", fs->name);
        diag_label("a thread's function is int f(void), int f(owned T *x) or int f(shared T *x)");
        note_at(&toks[fs->tok], "'%s' is declared here", fs->name);
        if (!ret_int)
            diag_note("it returns %s, not int", type_pc(r));
        if (p && !owned && !type_sendable(p, &why))
            diag_note("its parameter is not Sendable: %s", thread_why_text(&why));
        diag_help("spawn(f, move(x)) starts int f(owned T *x) or int f(shared T *x), and spawn(f) "
                  "starts int f(void)");
        return t;
    }
    if (owned && !type_sendable(p, &why)) {
        error_node(f, "'%s' takes %s, which is not Sendable", fs->name, type_pc(p));
        diag_label("%s", shared ? "what it points at would be read by several threads"
                                : "its argument would be moved to another thread");
        note_at(&toks[fs->tok], "'%s' is declared here", fs->name);
        diag_note("%s", thread_why_text(&why));
        if (shared)
            diag_help("a shared pointer goes to a thread when what it points at is Sendable and "
                      "Shareable: numbers, owned values, atomics, Mutexes, and structs of them");
        else
            diag_help("only what no other thread can reach is moved to a thread: owned values, numbers, "
                      "atomics, Mutexes, and structs of them");
        return t;
    }
    if (none && x) {
        error_node(x, "'%s' takes no argument", fs->name);
        diag_label("given one here");
        diag_help("spawn(%s) starts it", fs->name);
        return t;
    }
    if (owned && !x) {
        error_node(e, "'%s' takes an argument: spawn() gives it one", fs->name);
        diag_label("none given");
        if (shared)
            diag_help("spawn(%s, share(s)) gives the thread one more owner of s, spawn(%s, move(s)) "
                      "this one", fs->name, fs->name);
        else
            diag_help("spawn(%s, move(x)) moves x to the thread", fs->name);
        return t;
    }
    if (owned) {
        convert(p, x, CV_VALUE, "the thread's argument");
        int k = ++ntemp;
        edit_skip_pieces(e->first, e->last, pieces(
            piece_text(fmt("({ %s = (", type_c(p, fmt("pc_x%d", k)))), piece_range(x->pf, x->pl),
            piece_text(fmt("); pc_thread *pc_t%d = pc_spawn(pc_thread_%s, (void *)pc_x%d); if (!pc_t%d) "
                           "%s(&pc_x%d); pc_t%d; })", k, fs->name, k, k, release_fn(p), k, k)), NULL));
    } else {
        edit_skip_pieces(e->first, e->last, piece_text(fmt("pc_spawn(pc_thread_%s, 0)", fs->name)));
    }
    spawn_use(fs->name, owned, fn ? fn->first : e->first);
    return t;
}

/* --- share (PERSONALC.md 4.6) -----------------------------------------------------------------
 * share(move(p)) is ({ T *pc_oN = (p); const T *pc_sN = pc_share(pc_oN,
 * sizeof *pc_oN); if (pc_sN) pc_free(pc_oN); else release(&pc_oN); pc_sN; }):
 * the object copied once into a counted block, p's block freed without
 * dropping its fields (the copy's now), or p released as it was when there
 * is no memory. share(s) of a shared pointer is ({ const T *pc_sN = (s);
 * pc_share_add((void *)pc_sN); pc_sN; }), one more owner. */
static struct type *share_builtin(struct node *e)
{
    struct node *x = e->a;
    struct type *a = expr(x);
    sync_use();
    if (!a || a->kind == TY_UNKNOWN)
        return type_new(TY_UNKNOWN);
    int k = ++ntemp;
    if (a->kind == TY_PTR && a->own == OWN_SHARED) {
        if (x->kind == N_MOVE) {
            const char *v = expr_text(x->a);
            error_node(e, "share() of move(%s): the owner is given as it is", v);
            diag_label("no owner is made");
            diag_help("write move(%s) to give this owner away, or share(%s) to make one more", v, v);
            return a;
        }
        need_nonnull(x);
        struct type *t = type_copy(a);
        t->optional = t->is_const = false;
        edit_skip_pieces(e->first, e->last, pieces(
            piece_text(fmt("({ %s = (", type_c(t, fmt("pc_s%d", k)))), piece_range(x->pf, x->pl),
            piece_text(fmt("); pc_share_add((void *)pc_s%d); pc_s%d; })", k, k)), NULL));
        return t;
    }
    if (a->kind != TY_PTR || a->own != OWN_OWNED || type_is_thread(a)) {
        error_node(x, "share() takes an owned pointer, or a shared one");
        diag_label("this is %s", type_pc(a));
        if (a->kind == TY_SLICE && a->own == OWN_OWNED)
            diag_help("share a struct that holds the slice as an owned Option<Slice<...>> field");
        return type_new(TY_UNKNOWN);
    }
    struct type *t = type_ptr(a->base);
    t->own = OWN_SHARED;
    t->optional = true;
    if (!owned_source(x, "share()"))
        return t;
    if (a->optional)
        need_nonnull(x);
    struct thread_why why;
    bool sendable = type_sendable(a->base, &why);
    if (!sendable || !type_shareable(a->base, &why)) {
        error_node(e, "share() of %s, which is not %s", type_pc(a), sendable ? "Shareable" : "Sendable");
        diag_label("any owner's thread reads it, and the last one's drops it");
        diag_note("%s", thread_why_text(&why));
        diag_help("share what any thread may read and drop: numbers, owned values, atomics, Mutexes, "
                  "and structs of them");
        return t;
    }
    struct type *o = type_copy(a);
    o->optional = false;
    edit_skip_pieces(e->first, e->last, pieces(
        piece_text(fmt("({ %s = (", type_c(o, fmt("pc_o%d", k)))), piece_range(x->pf, x->pl),
        piece_text(fmt("); %s = pc_share(pc_o%d, sizeof *pc_o%d); if (pc_s%d) pc_free(pc_o%d); "
                       "else %s(&pc_o%d); pc_s%d; })", type_c(t, fmt("pc_s%d", k)), k, k, k, k,
                       release_fn(o), k, k)), NULL));
    return t;
}

/* an array as C's ?: and comma make it: a pointer to its elements */
static struct type *decayed(struct type *t)
{
    return t && t->kind == TY_ARRAY ? type_ptr(t->base) : t;
}

static bool is_borrow_kind(int own)
{
    return own == OWN_BORROW || own == OWN_BORROW_MUT;
}

/* ?:'s type, from both arms (C's: an array arm a pointer). A pointer or a
 * slice is what either arm may be: const, optional or a read-only borrow
 * when either is, a borrow mut when both are, raw when one is (a borrow
 * and a raw pointer), an array parameter's length the shorter; owned or
 * shared only when both are, else refused. A NULL arm takes the other's,
 * optional. A slice arm of another C type (borrow mut where borrow is the
 * whole's) is made the whole's in C. */
static struct type *cond_type(struct node *e)
{
    struct node *xn = e->b ? e->b : e->a, *yn = e->c;
    struct type *x = decayed(xn->type), *y = decayed(yn->type);
    if (e->b && is_null_const(xn) && y) {
        struct type *t = type_copy(y);
        t->optional = type_is_ptr(t) || t->kind == TY_SLICE;
        return t;
    }
    if (is_null_const(yn) && x) {
        struct type *t = type_copy(x);
        t->optional = type_is_ptr(t) || t->kind == TY_SLICE;
        return t;
    }
    if (!x || !y)
        return x;
    bool ptrs = x->kind == TY_PTR && y->kind == TY_PTR && x->base && y->base && x->base->kind != TY_FUNC &&
                y->base->kind != TY_FUNC;
    bool slices = x->kind == TY_SLICE && y->kind == TY_SLICE && x->base && y->base;
    if (!ptrs && !slices) {
        /* a value of either: what neither arm may be done with */
        struct type *fx = type_func_of(x), *fy = type_func_of(y);
        bool px = x->kind == TY_PTR || x->kind == TY_SLICE, py = y->kind == TY_PTR || y->kind == TY_SLICE;
        if (y->kind == TY_UNKNOWN || (fx && fy && !fy->safe))
            return y;
        if (is_float(y) && x->kind != TY_UNKNOWN && !px && !fx)
            return (struct type *)wider_float(x, y);
        if (fx && fy ? fx->safe && !type_func_match(fx, fy) : (px || py || fx || fy) && x->kind != TY_UNKNOWN) {
            if (e->pc && !e->in_unsafe) {
                error_node(e, "?: of %s and %s", type_pc(x), type_pc(y));
                diag_label("its value is either, and they are not of one type");
            }
            return type_new(TY_UNKNOWN);
        }
        return x;
    }
    if (e->pc && !e->in_unsafe && x->base->kind != TY_VOID && y->base->kind != TY_VOID &&
        !(type_same(x->base, y->base) && type_words(x->base, y->base, false) && !type_has_vla(x->base))) {
        error_node(e, "?: of %s and %s", type_pc(x), type_pc(y));
        diag_label("its value is either, and they are not of one type");
        return type_new(TY_UNKNOWN);
    }
    struct type *t = type_copy(x);
    if (y->base->kind == TY_UNKNOWN)
        t->base = y->base;
    t->optional = x->optional || y->optional;
    t->guard = x->guard && y->guard;
    t->fixed = x->fixed > 0 && y->fixed > 0 ? (x->fixed < y->fixed ? x->fixed : y->fixed) : 0;
    if (ptrs && y->base->kind == TY_VOID && x->base->kind != TY_VOID)
        t->base = y->base;              /* C's: void * when either is */
    if ((x->base->is_const || y->base->is_const) && !t->base->is_const)
        t->base = read_only(t->base);
    if (x->own != y->own) {
        if (is_borrow_kind(x->own) && is_borrow_kind(y->own)) {
            t->own = OWN_BORROW;
        } else if ((x->own == OWN_NONE && is_borrow_kind(y->own)) ||
                   (y->own == OWN_NONE && is_borrow_kind(x->own))) {
            t->own = OWN_NONE;          /* not known to be a borrow */
        } else if (e->pc && !e->in_unsafe) {
            error_node(e, "?: of %s and %s", type_pc(x), type_pc(y));
            diag_label("its value is either, and they differ in who releases what they point at");
            diag_help("use if and else, each arm with its own call or variable");
            t->own = OWN_BORROW;        /* refused: nothing more said of it */
        } else {
            t->own = OWN_NONE;
        }
    }
    if (slices) {
        /* in C a borrow is a slice of const elements: each arm the whole's type */
        const char *name = slice_name(t);
        slice_use(t, fn ? fn->first : e->first);
        struct node *arm[2] = { xn, yn };
        for (int i = 0; i < 2; i++)
            if (strcmp(slice_name(arm[i]->type), name)) {
                edit_pre(arm[i]->pf, fmt("PC_CV(%s, ", name));
                edit_post(arm[i]->pl, ")");
            }
    }
    return t;
}

/* a _Generic's type: its values' when they are of one; numbers of several
 * are a number; else it is not worked out which one it is (unfollowed) */
static struct type *generic_type(struct node *e)
{
    bool one = true, numbers = true;
    struct type *t = NULL;
    for (int i = 0; i < e->nlist; i++) {
        struct type *a = decayed(e->list[i]->type);
        numbers &= a->kind == TY_INT || a->kind == TY_FLOAT || a->kind == TY_BOOL || a->kind == TY_ENUM;
        t = t ? t : a;
        struct type *ft = type_func_of(t), *fa = type_func_of(a);
        one &= type_match(t, a) && (!ft || (ft->safe == fa->safe && type_func_match(ft, fa)));
    }
    if (one && t)
        return t;
    for (int i = 0; numbers && i < e->nlist; i++)
        if (is_float(e->list[i]->type))
            return e->list[i]->type;            /* it may be this one: its range is not known */
    t = type_new(TY_UNKNOWN);
    t->spelling = numbers ? NULL : "that of one of several values";
    return t;
}

static struct type *expr1(struct node *e)
{
    if (!e)
        return NULL;
    struct type *t = NULL;
    switch (e->kind) {
    case N_NUM: {
        /* C's type of the literal: its suffix, and for an integer
         * without L the first of int, unsigned (not for decimal), long,
         * unsigned long that holds it */
        const char *s = toks[e->first].text;
        bool hex = s[0] == '0' && (s[1] == 'x' || s[1] == 'X');
        bool fl = hex ? (strchr(s, '.') || strchr(s, 'p') || strchr(s, 'P'))
                      : (strchr(s, '.') || strchr(s, 'e') || strchr(s, 'E'));
        size_t n = strlen(s);
        if (fl) {
            char last = n ? (char)(s[n - 1] | 32) : 0;
            t = type_new(TY_FLOAT);
            t->spelling = last == 'f' ? "float" : last == 'l' ? "long double" : "double";
            break;
        }
        bool u = false;
        int l = 0;
        while (n && strchr("uUlL", s[n - 1])) {
            if ((s[n - 1] | 32) == 'u')
                u = true;
            else
                l++;
            n--;
        }
        unsigned long long v = strtoull(s, NULL, 0);
        bool dec = !(s[0] == '0' && n > 1);
        if (!l && !u && v <= 0x7fffffffULL) {
            t = t_int;
            break;
        }
        t = type_new(TY_INT);
        if (!l && v <= 0xffffffffULL && (u || !dec))
            t->spelling = "unsigned int", t->is_unsigned = true;
        else if (!l && u)
            t->spelling = "unsigned long", t->is_unsigned = true;
        else if (!l)
            t->spelling = v <= 0x7fffffffffffffffULL ? "long" : "unsigned long",
            t->is_unsigned = v > 0x7fffffffffffffffULL;
        else
            t->spelling = fmt("%s%s", u ? "unsigned " : "", l >= 2 ? "long long" : "long"),
            t->is_unsigned = u;
        break;
    }
    case N_CHAR:
        t = t_int;
        break;
    case N_STR:
        /* const char: a literal is read-only data (lent as borrow, never
         * borrow mut; its elements never written) */
        t = type_new(TY_ARRAY);
        t->base = t_cchar;
        break;
    case N_IDENT:
        if (!e->sym) {
            if (e->name && !strcmp(e->name, "nullptr")) {
                t = type_new(TY_NULLPTR);
                break;
            }
            /* C23's words; before it <stdbool.h>'s macros, or pecc's C says there is none */
            if (e->name && (!strcmp(e->name, "true") || !strcmp(e->name, "false"))) {
                t = t_int;
                break;
            }
            bool func = !strcmp(e->name, "__func__") || !strcmp(e->name, "__FUNCTION__") ||
                        !strcmp(e->name, "__PRETTY_FUNCTION__");
            if (e->pc && strncmp(e->name, "__builtin_", 10) && !func) {
                error_at(&toks[e->first], "'%s' is not declared", e->name);
                diag_label("not declared before this use");
                if (!strcmp(e->name, "NULL"))
                    diag_help("NULL comes from <stddef.h>: #include <stddef.h>");
                else
                    diag_help("declare it before this line, or #include the header that declares it");
            }
            t = type_new(TY_UNKNOWN);
            if (func) {             /* a const char array of its name */
                t = type_new(TY_ARRAY);
                t->base = t_cchar;
            }
            break;
        }
        t = e->sym->type;
        /* a global or a static local that may change: any function and
         * any thread may use it, and no borrow rule sees that, so it is
         * read and written in unsafe { } only; const ones are read anywhere,
         * atomic ones used anywhere (only through the built-ins: 5.5) */
        if (e->sym->kind == S_VAR && (e->sym->global || e->sym->is_static) && e->pc && !e->in_unsafe &&
            !unevaluated && !never_written(t) && !all_sync(t)) {
            error_at(&toks[e->first], "'%s' is a %s that may change, used outside unsafe { }",
                     e->name, e->sym->global ? "global" : "static local");
            diag_label("any function and any thread may change it");
            diag_help("make it const, pass it as a parameter, or use it inside unsafe { }");
        }
        /* a borrowed slice parameter is its two parameters: where a slice
         * value is wanted, one is made of them (indexes, len and slice
         * arguments use them as they are: split_ptr, split_len) */
        if (split_param(e))
            edit_replace(e->first, fmt("((%s){ pc_p_%s, pc_n_%s })", slice_name(t), e->name, e->name));
        break;
    case N_CALL:
        t = call(e);
        break;
    case N_INDEX: {
        struct type *b = expr(e->a);
        expr(e->b);
        not_float(e->b, "an index");
        unkept_owner(e->a);
        int lb = e->a->pl + 1;
        t = b && b->base ? b->base : type_new(TY_UNKNOWN);
        if (!b || !e->pc) {
            break;
        } else if (b->kind == TY_SLICE) {
            need_nonnull(e->a);
            struct made m;
            bool keyed = (pure(e->b) || post_index(e)) && check_key(e, b, &m);
            if (keyed && known_index(e, &m)) {
                unchecked(&m);
            } else if (is_proven(e->a, e->b)) {
                if (split_param(e->a))
                    edit_skip_pieces(e->a->pf, e->a->pl, slice_part(e->a, "ptr"));
                else
                    edit_post(e->a->pl, ".ptr");
            } else if (pure(e->a) && pure(e->b)) {
                /* the check in line (pecc inlines no function), before the
                 * access: a compare, and a call only when it fails; both
                 * read twice, pure */
                edit_skip_pieces(e->first, e->last, pieces(
                    piece_text("(*((pc_size)("), piece_range(e->b->pf, e->b->pl), piece_text(") < "),
                    slice_part(e->a, "len"), piece_text(fmt(" ? (void)0 : pc_oob(%s, ", where(lb))),
                    piece_range(e->b->pf, e->b->pl), piece_text(", "), slice_part(e->a, "len"),
                    piece_text("), &"), slice_part(e->a, "ptr"), piece_text("["),
                    piece_range(e->b->pf, e->b->pl), piece_text("]))"), NULL));
                if (keyed)
                    note_made(&m);
            } else if (pure(e->a)) {
                /* an index read once (s[n++], s[t[i]]): kept in a local of
                 * a statement expression, the check in line as above */
                const char *k = fmt("pc_k%d", ++ntemp);
                edit_skip_pieces(e->first, e->last, pieces(
                    piece_text(fmt("(*({ pc_size %s = (pc_size)(", k)), piece_range(e->b->pf, e->b->pl),
                    piece_text(fmt("); %s < ", k)), slice_part(e->a, "len"),
                    piece_text(fmt(" ? (void)0 : pc_oob(%s, %s, ", where(lb), k)), slice_part(e->a, "len"),
                    piece_text("); &"), slice_part(e->a, "ptr"), piece_text(fmt("[%s]; }))", k)), NULL));
            } else {
                edit_pre(e->first, fmt("(*%s_at(", slice_name(b)));
                edit_replace(lb, ", ");
                edit_replace(e->last, fmt(", %s))", where(lb)));
            }
            /* the elements' mutability: through the slice */
            if (!slice_mut(b) || read_only_via(e))
                t = read_only(t);
        } else if (b->kind == TY_ARRAY) {
            if (read_only_via(e))
                t = read_only(t);
            /* a variable-length array's length is sizeof of the array's
             * expression, which C evaluates: it would run twice */
            if (b->arrlen < 0 && side_effects(e->a)) {
                error_node(e, "an array of variable length indexed through an expression with "
                           "side effects");
                diag_label("measuring its length evaluates it again");
                diag_help("do the side effects first, in a statement of their own");
                break;
            }
            struct made m;
            bool keyed = (pure(e->b) || post_index(e)) && check_key(e, b, &m);
            if (keyed && !is_proven(e->a, e->b) && known_index(e, &m)) {
                unchecked(&m);
            } else if (!is_proven(e->a, e->b) && pure(e->b)) {
                /* in line, as for a slice: the check before the tokens a[i],
                 * which stay where they are with their own edits (an index in
                 * the array's expression starts at the same token: m[i][j]);
                 * the array evaluated once, the other two are in sizeof */
                struct piece *pre = pieces(
                    piece_text("(*((pc_size)("), piece_range(e->b->pf, e->b->pl), piece_text(") < PC_COUNT("),
                    piece_range(e->a->pf, e->a->pl),
                    piece_text(fmt(") ? (void)0 : pc_oob(%s, ", where(lb))),
                    piece_range(e->b->pf, e->b->pl), piece_text(", PC_COUNT("),
                    piece_range(e->a->pf, e->a->pl), piece_text(")), &"), NULL);
                m.npre = 0;
                for (struct piece *p = pre; p; p = p->next)
                    m.npre++;
                m.pre = pre;
                m.post = piece_text("))");
                edit_pre_pieces(e->first, pre);
                edit_post_pieces(e->last, m.post);
                if (keyed)
                    note_made(&m);
            } else if (!is_proven(e->a, e->b)) {
                /* an index read once: kept in a local first; the array's
                 * tokens stay in place, [i] becomes [k] */
                const char *k = fmt("pc_k%d", ++ntemp);
                /* (of an array a call returned, which ends with the statement, the element's value) */
                bool ends = temporary_place(e->a) != NULL;
                if (ends && t->kind == TY_ARRAY)
                    of_temporary(e->a, "its row");
                edit_pre_pieces(e->first, pieces(
                    piece_text(fmt("%s({ pc_size %s = (pc_size)(", ends ? "(" : "(*", k)), piece_range(e->b->pf, e->b->pl),
                    piece_text(fmt("); %s < PC_COUNT(", k)), piece_range(e->a->pf, e->a->pl),
                    piece_text(fmt(") ? (void)0 : pc_oob(%s, %s, PC_COUNT(", where(lb), k)),
                    piece_range(e->a->pf, e->a->pl), piece_text(ends ? ")); " : ")); &"), NULL));
                edit_skip_pieces(lb, e->last, piece_text(fmt("[%s]", k)));
                edit_post(e->last, "; }))");
            }
        } else if (b->kind == TY_PTR && b->fixed > 0) {
            /* an array parameter of its length (borrow T a[N], 4.4): checked
             * against N, the pointer's tokens left in place */
            if (b->own == OWN_BORROW || read_only_via(e))
                t = read_only(t);
            if (pure(e->b)) {
                edit_pre_pieces(e->first, pieces(
                    piece_text("(*((pc_size)("), piece_range(e->b->pf, e->b->pl),
                    piece_text(fmt(") < %ldu ? (void)0 : pc_oob(%s, ", b->fixed, where(lb))),
                    piece_range(e->b->pf, e->b->pl), piece_text(fmt(", %ldu), &", b->fixed)), NULL));
                edit_post(e->last, "))");
            } else {
                const char *k = fmt("pc_k%d", ++ntemp);
                edit_pre_pieces(e->first, pieces(
                    piece_text(fmt("(*({ pc_size %s = (pc_size)(", k)), piece_range(e->b->pf, e->b->pl),
                    piece_text(fmt("); %s < %ldu ? (void)0 : pc_oob(%s, %s, %ldu); &", k, b->fixed, where(lb), k,
                                   b->fixed)), NULL));
                edit_skip_pieces(lb, e->last, piece_text(fmt("[%s]", k)));
                edit_post(e->last, "; }))");
            }
        } else if (b->kind == TY_PTR && b->own != OWN_NONE) {
            if (!e->in_unsafe) {
                error_at(&toks[lb], "%s points at one value", type_pc(b));
                diag_label("indexed here");
                diag_help("only a slice or an array is indexed: use *p, or make it a Slice<...>");
            }
        } else if (b->kind == TY_PTR) {
            need_unsafe(e, "indexing a raw pointer", "how many values it points at is not known",
                        "make it a Slice<T>, which carries its length and is checked; or index it "
                        "inside unsafe { }");
        } else if (b->kind != TY_UNKNOWN) {
            /* C's i[a], a vector's element: no check is made of these */
            need_unsafe(e, fmt("indexing %s", type_pc(b)), "the index is not checked",
                        "only a slice or an array is indexed: write a[i], the array first");
        } else {
            unfollowed(e->a, "indexed");
        }
        break;
    }
    case N_MEMBER: {
        e->a->atomic_ok = true;     /* a Mutex or a Condvar before '.': refused below */
        struct type *b = expr(e->a);
        unkept_owner(e->a);
        bool arrow = !strcmp(e->op, "->");
        struct type *st = b;
        struct type *sb = arrow && b && b->kind == TY_PTR ? b->base : b;
        if (sb && (sb->kind == TY_MUTEX || sb->kind == TY_COND) && e->pc) {
            const char *x = arrow ? fmt("*%s", expr_text(e->a)) : expr_text(e->a);
            if (sb->kind == TY_MUTEX) {
                error_node(e, "'%s' is %s: its value is reached only through lock()", x, atomic_pc(sb));
                diag_label("'%s%s' here", e->op, e->name);
                diag_help("LockGuard<%s> g = lock(%s); then g-> (or *g) is the value while the lock is held",
                          type_pc(sb->base), x);
            } else {
                error_node(e, "'%s' is a Condvar: it has no fields", x);
                diag_label("'%s%s' here", e->op, e->name);
                diag_help("wait(), signal() and broadcast() use it");
            }
            t = type_new(TY_UNKNOWN);
            break;
        }
        if (arrow)
            unfollowed(e->a, "used with ->");
        if (b && arrow && b->kind == TY_PTR) {
            st = b->base;
            if (e->pc && b->own == OWN_NONE)
                need_unsafe(e, fmt("'->' through the raw pointer '%s'", e->a->name ? e->a->name : "?"),
                            "a raw pointer may dangle or be NULL",
                            "make it a borrow or an owned pointer (borrow T *, owned T *)");
            need_nonnull(e->a);
        } else if (b && arrow && b->kind == TY_ARRAY) {
            st = b->base;
            need_unsafe(e, "'->' of an array", "an array is indexed, not dereferenced", fmt("write a[0].%s", e->name));
        }
        if (b && b->kind == TY_SLICE && !arrow) {
            if (e->pc && !e->in_unsafe) {
                error_node(e, "a slice's .%s is for unsafe { }", e->name);
                diag_help("len(s) is its length, s[i] its elements");
            }
            t = !strcmp(e->name, "len") ? t_size : type_ptr(b->base);
            break;
        }
        struct field *f = st ? type_field(st, e->name) : NULL;
        t = f ? f->type : type_new(TY_UNKNOWN);
        if (st && st->kind == TY_UNKNOWN)
            t->spelling = st->spelling;
        if (f && (st->is_const || read_only_via(e)))
            t = read_only(t);
        break;
    }
    case N_POSTINC:
    case N_POSTDEC:
    case N_PREINC:
    case N_PREDEC: {
        e->a->atomic_ok = true;
        t = expr(e->a);
        if (t && t->atomic && e->pc) {
            atomic_misuse(e->a, e);
            break;
        }
        written(e->a);
        if (t && t->kind == TY_PTR && e->pc) {
            if (t->own != OWN_NONE) {
                error_node(e, "%s is not moved by arithmetic", type_pc(t));
                diag_help("use a slice and an index, or subslice()");
            } else
                need_unsafe(e, "pointer arithmetic", "the pointer it makes is not checked",
                            "use a slice and an index, or subslice()");
        }
        break;
    }
    case N_UNARY: {
        const char *op = e->op;
        if (!strcmp(op, "!")) {
            cond(e->a);
            t = t_int;
            break;
        }
        if (!strcmp(op, "&"))
            e->a->atomic_ok = true;
        struct type *a = expr(e->a);
        if (!strcmp(op, "&") && a && a->atomic && e->pc)
            atomic_misuse(e->a, e);
        if (!strcmp(op, "&")) {
            t = type_ptr(a ? a : type_new(TY_UNKNOWN));
            t->own = a && a->is_const ? OWN_BORROW : OWN_BORROW_MUT;
            struct sym *r = expr_root(e->a);
            if (r && unparen(e->a)->kind == N_IDENT)
                r->addr_taken = true;
            if (a && a->kind == TY_FUNC) {
                t->own = OWN_NONE;
            }
        } else if (!strcmp(op, "*")) {
            unfollowed(e->a, "used with *");
            unkept_owner(e->a);
            t = a && a->base ? a->base : type_new(TY_UNKNOWN);
            if (a && a->kind == TY_PTR && e->pc) {
                if (a->own == OWN_NONE && a->base->kind != TY_FUNC)
                    need_unsafe(e, fmt("'*' of the raw pointer%s%s", e->a->name ? " " : "",
                                       e->a->name ? e->a->name : ""), "a raw pointer may dangle or be NULL",
                                "make it a borrow or an owned pointer (borrow T *, owned T *)");
                need_nonnull(e->a);
                if (read_only_via(e))
                    t = read_only(t);
            } else if (a && a->kind == TY_ARRAY && e->pc) {
                need_unsafe(e, "'*' of an array", "an array is indexed, not dereferenced", "write a[0]");
            }
        } else {
            t = a;
        }
        break;
    }
    case N_CAST: {
        struct type *a = expr(e->a);
        t = e->type;
        if (!e->pc || e->in_unsafe)
            break;
        float_int(t, e->a, "the cast");
        if (t->kind == TY_SLICE) {
            error_node(e, "a slice is not made by a cast");
            diag_help("subslice() or an array makes one; from_raw(p, n) in unsafe { } from a pointer");
        } else if (t->kind == TY_PTR && !is_null_const(e->a) && !(a && a->kind == TY_FUNC))
            need_unsafe(e, fmt("a cast to %s", type_pc(t)), "the pointer it makes is not checked", NULL);
        else if (t->kind == TY_PTR && a && a->kind == TY_FUNC &&
                 (!type_func_of(t) || !type_same(type_func_of(t), a) || !a->safe))
            need_unsafe(e, fmt("a cast to %s", type_pc(t)),
                        !a->safe ? "the function is plain C, not declared safe"
                                 : "a call through it would pass the wrong arguments",
                        NULL);
        else if (a && (is_owned(a) || a->kind == TY_SLICE) && t->kind != TY_VOID) {
            error_node(e, "a cast does not change %s", type_pc(a));
            diag_help("leave out the cast");
        }
        break;
    }
    case N_SIZEOF:
    case N_ALIGNOF:
        cond_ctx++;                 /* not evaluated: its checks are not made */
        unevaluated++;
        if (!e->is_typename)
            expr(e->a);
        if (!e->is_typename && e->pc && !e->in_unsafe && type_has_vla(e->a->type) && side_effects(e->a)) {
            error_node(e, "sizeof of an array of variable length, with side effects");
            diag_label("measuring its length evaluates it");
            diag_help("do the side effects first, in a statement of their own");
        }
        unevaluated--;
        cond_ctx--;
        t = t_size;
        break;
    case N_BINARY: {
        const char *op = e->op;
        if (!strcmp(op, "&&") || !strcmp(op, "||")) {
            cond(e->a);
            /* the right operand runs only when the left one is true (&&) or false (||) */
            int keep = nknown;
            cond_facts(e->a, !strcmp(op, "&&"), e->a);
            cond_ctx++;             /* evaluated only sometimes */
            cond(e->b);
            cond_ctx--;
            nknown = keep;
            t = t_int;
            break;
        }
        struct type *a = expr(e->a), *b = expr(e->b);
        unkept(e->a);
        unkept(e->b);
        bool cmp = !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<") || !strcmp(op, ">") ||
                   !strcmp(op, "<=") || !strcmp(op, ">=");
        if (cmp) {
            t = t_int;
            bool eq = op[1] == '=' && (op[0] == '=' || op[0] == '!');
            struct node *sl = a && a->kind == TY_SLICE ? e->a : b && b->kind == TY_SLICE ? e->b : NULL;
            if (sl) {
                struct node *other = sl == e->a ? e->b : e->a;
                if (!eq || !is_null_const(other)) {
                    error_node(e, "a slice is compared only with NULL");
                    diag_help("compare its elements, or len(s)");
                } else {
                    edit_pre(sl->pf, "(");
                    edit_post(sl->pl, ").ptr");
                }
            }
            break;
        }
        bool pa = a && (a->kind == TY_PTR || a->kind == TY_ARRAY);
        bool pb = b && (b->kind == TY_PTR || b->kind == TY_ARRAY);
        if ((pa || pb) && (!strcmp(op, "+") || !strcmp(op, "-")) && e->pc) {
            struct type *p = pa ? a : b;
            if (p->kind == TY_PTR && p->own != OWN_NONE && !e->in_unsafe) {
                error_node(e, "%s is not moved by arithmetic", type_pc(p));
                diag_help("use a slice and an index, or subslice()");
            } else
                need_unsafe(e, "pointer arithmetic", "the pointer it makes is not checked",
                            "use a slice and an index, or subslice()");
            t = pa && pb ? t_size : p->kind == TY_ARRAY ? type_ptr(p->base) : p;
            break;
        }
        if (is_float(a) || is_float(b))
            t = (struct type *)wider_float(a, b);
        else if (untracked(a) || untracked(b))
            t = untracked(a) ? a : b;       /* it may be a double */
        else
            t = a && a->kind == TY_INT ? a : b;
        if (!t)
            t = t_int;
        if (!strcmp(op, "/") || !strcmp(op, "%"))
            lower_div(e, a, b);
        else if (!strcmp(op, "<<") || !strcmp(op, ">>"))
            lower_shift(e, e->a, e->b, a, b);
        break;
    }
    case N_ASSIGN: {
        struct type *a;
        struct node *target = unparen(e->a);
        target->write_use = true;
        target->atomic_ok = true;
        int before = pc_errors;
        a = expr(e->a);
        bool sound = pc_errors == before;   /* (not made()->f = v: made() is never released) */
        struct type *bt = expr(e->b);
        t = a;
        if (a && !a->atomic && (!strcmp(e->op, "/=") || !strcmp(e->op, "%=")))
            lower_div_assign(e, a, bt);
        else if (a && !a->atomic && (!strcmp(e->op, "<<=") || !strcmp(e->op, ">>=")))
            lower_shift(e, e->a, e->b, a, bt);
        if (a && a->atomic && e->pc) {
            atomic_misuse(e->a, e);
            break;
        }
        if (a && (a->kind == TY_MUTEX || a->kind == TY_COND) && e->pc) {
            sync_misuse(e->a, e);
            break;
        }
        written(e->a);
        if (!a || !e->pc)
            break;
        if (strcmp(e->op, "=")) {
            /* i *= 1.5 is i = i * 1.5 */
            struct node v = *e;
            v.kind = N_BINARY;
            v.op = fmt("%c", e->op[0]);
            v.type = bt;
            float_int(a, &v, fmt("'%s'", expr_text(target)));
            if (a->kind == TY_PTR && e->pc && !a->guard) {      /* (a guard: said by flow) */
                if (a->own != OWN_NONE) {
                    error_node(e, "%s is not moved by arithmetic", type_pc(a));
                    diag_help("use a slice and an index, or subslice()");
                } else
                    need_unsafe(e, "pointer arithmetic", "the pointer it makes is not checked",
                            "use a slice and an index, or subslice()");
            }
            break;
        }
        if (!e->in_unsafe && type_borrows(a)) {
            /* its borrows would change after the borrows of where it was made
             * were counted (4.3), as a borrow variable is not assigned again */
            error_node(target, "%s is assigned only where it is declared", type_pc(a));
            diag_label("it holds borrows");
            diag_help("declare a new variable with the new value");
            break;
        }
        if (!e->in_unsafe && type_is_borrow(a) && target->kind == N_MEMBER) {
            error_node(target, "a struct's borrow is given where the struct is made");
            diag_label("'%s' is %s", place_text(target), type_pc(a));
            diag_help("make a new struct with it: (struct ...){ .%s = ..., ... }", target->name);
            break;
        }
        if (!e->in_unsafe && type_is_borrow(a) && (target->kind == N_INDEX || target->kind == N_UNARY)) {
            error_node(target, "a borrow in memory is not assigned");
            diag_label("'%s' is %s", expr_text(target), type_pc(a));
            diag_help("what it borrows may end before it: keep a borrow in a variable of its own");
            break;
        }
        if (a->kind == TY_ARRAY && is_owned(a)) {
            error_node(target, "%s is not assigned whole", type_pc(a));
            diag_label("an array");
            diag_help("assign its elements one by one: each one's old value is released");
            break;
        }
        convert(a, e->b, CV_VALUE, fmt("'%s'", target->kind == N_IDENT || is_place(target) ?
                                       place_text(target) : expr_text(target)));
        if (is_owned(a) && owned_place(target)) {
            /* the new value made, then the old one released, then the new stored */
            int eq = e->a->pl + 1;
            edit_pre(e->first, fmt("PC_SET(%s, ", release_fn(a)));
            edit_replace(eq, ",");
            edit_post(e->last, ")");
        } else if (is_owned(a) && !e->in_unsafe && !through_raw(target) && sound) {
            error_node(target, "%s is assigned where no variable reaches it", type_pc(a));
            diag_label("its old value could not be released");
            if (owner_part(a))
                diag_note("%s owns its %s", type_pc(a), owner_part(a));
            diag_help("assign it where a local variable or a parameter reaches it: x = v, p->f = v, *p = v "
                      "or s[i] = v, with p a borrow mut or an owned pointer and s a slice or an array");
        }
        break;
    }
    case N_COND: {
        cond(e->a);
        int keep = nknown;
        cond_ctx++;
        cond_facts(e->a, true, e->a);
        if (e->b)
            expr(e->b);
        nknown = keep;
        cond_facts(e->a, false, e->a);
        expr(e->c);
        nknown = keep;
        cond_ctx--;
        t = cond_type(e);
        break;
    }
    case N_COMMA:
        expr(e->a);
        unkept(e->a);
        t = expr(e->b);
        if (t && t->kind == TY_ARRAY)   /* as C's comma operator: a pointer */
            t = type_ptr(t->base);
        break;
    case N_COMPLIT:
        expr(e->a);
        t = e->type;
        if (e->pc)
            init_sync(t, e->a, false);
        init_floats(t, e->a, fmt("(%s){ ... }", type_pc(t)));
        if (e->pc && !in_braces(t, e->a) && init_checked(t))
            init_owned(t, e->a, fmt("(%s){ ... }", type_pc(t)));
        break;
    case N_INIT:
        for (int i = 0; i < e->nlist; i++) {
            expr(e->list[i]);
            sync_copy(e->list[i]);
        }
        t = type_new(TY_UNKNOWN);
        break;
    case N_STMTEXPR: {
        struct node *b = e->a;
        const struct node *around = stmtexpr_value;
        stmtexpr_value = b->nlist ? b->list[b->nlist - 1] : NULL;
        cond_ctx++;
        stmt(e->a);
        cond_ctx--;
        stmtexpr_value = around;
        t = t_void;
        if (b->nlist && b->list[b->nlist - 1]->kind == N_EXPR)
            t = b->list[b->nlist - 1]->a->type;
        if (t && t->kind == TY_ARRAY)   /* gcc's value of ({ ... }): a pointer */
            t = type_ptr(t->base);
        /* what is declared in it ends with it: the value would outlive that */
        if (e->pc && !e->in_unsafe && t && (type_is_borrow(t) || type_owns(t) || type_borrows(t))) {
            error_node(e, "({ }) gives %s", type_pc(t));
            diag_label("what it is made of may end with the block");
            diag_help("declare the variable before it, and give it its value inside; or use a function");
            t = type_new(TY_UNKNOWN);
        }
        break;
    }
    case N_GENERIC:
        cond_ctx++;
        expr(e->a);
        for (int i = 0; i < e->nlist; i++)
            expr(e->list[i]);
        cond_ctx--;
        t = generic_type(e);
        break;
    case N_BUILTIN:
        if (strcmp(e->name, "__builtin_offsetof") && strcmp(e->name, "__builtin_types_compatible_p"))
            need_unsafe(e, e->name, "a compiler built-in: not checked", NULL);
        t = type_new(TY_UNKNOWN);
        break;
    case N_LABELADDR:
        need_unsafe(e, "a label's address", NULL, NULL);
        t = type_ptr(t_void);
        break;
    case N_MOVE: {
        struct type *a = expr(e->a);
        struct node *x = unparen(e->a);
        t = a;
        if (a && a->guard) {
            error_node(e, "a LockGuard is not moved");
            diag_label("its lock is let go where its scope ends");
            diag_help("unlock(%s) lets go of it sooner; to give a function the value, lend the guard "
                      "(a borrow mut)", expr_text(x));
            break;
        }
        /* a local holding a Mutex, a Condvar or an atomic is moved, never copied (5.3) */
        bool sync_local = a && (a->kind == TY_STRUCT || a->kind == TY_UNION) && type_sync_held(a) &&
                          is_local_var(x);
        if (a && a->kind == TY_ARRAY && is_owned(a)) {
            error_node(e, "an array is not moved");
            diag_label("this is %s", type_pc(a));
            diag_help("move its elements one by one; the array releases what is left where its scope ends");
            t = type_new(TY_UNKNOWN);
            break;
        }
        if (!sync_local && (!is_owned(a) || !(is_local_var(x) || (is_place(x) && a->optional) ||
                                              option_place(x)))) {
            error_node(e, "move() takes an owned local variable or parameter, or an "
                       "Option<owned ...> field or element (left NULL)");
            if (a)
                diag_label("this is %s", type_pc(a));
            break;
        }
        moved_out(e, x);
        /* a place evaluated once: an element's index (and its check) */
        edit_replace(e->first, is_local_var(x) || is_place(x) ? "PC_TAKE" : "PC_TAKE_AT");
        break;
    }
    case N_RELEASE: {
        struct type *a = expr(e->a);
        struct node *x = unparen(e->a);
        t = t_void;
        if (a && a->guard) {
            error_node(e, "a LockGuard is not released");
            diag_help("unlock(%s) lets go of its lock", expr_text(x));
            break;
        }
        if (a && a->kind == TY_ARRAY && is_owned(a)) {
            error_node(e, "an array is not released whole");
            diag_label("this is %s", type_pc(a));
            diag_help("release its elements one by one; the array releases what is left where its scope ends");
            break;
        }
        if (!is_owned(a) || !(is_local_var(x) || (is_place(x) && a->optional) || option_place(x))) {
            error_node(e, "release() takes an owned local variable or parameter, or an "
                       "Option<owned ...> field or element (left NULL)");
            if (a)
                diag_label("this is %s", type_pc(a));
            break;
        }
        moved_out(e, x);
        edit_replace(e->first, release_fn(a));
        edit_post(e->first + 1, "&");
        break;
    }
    case N_LEN: {
        struct type *a = expr(e->a);
        unkept(e->a);
        t = t_size;
        if (a && a->kind == TY_SLICE && split_param(e->a)) {
            edit_skip_pieces(e->first, e->last, slice_part(e->a, "len"));
        } else if (a && a->kind == TY_SLICE) {
            edit_replace(e->first, "");
            edit_post(e->last, ".len");
        } else if (a && a->kind == TY_ARRAY) {
            edit_replace(e->first, "PC_COUNT");
        } else {
            error_node(e, "len() of %s", type_pc(a));
            diag_label("only a slice or an array has a length");
        }
        break;
    }
    case N_SUBSLICE: {
        struct type *a = expr(e->a);
        expr(e->b);
        expr(e->c);
        not_float(e->b, "where a subslice starts");
        not_float(e->c, "a subslice's length");
        unkept_owner(e->a);
        if (a && a->kind == TY_SLICE) {
            need_nonnull(e->a);
            t = type_copy(a);
            t->optional = false;
            t->own = slice_mut(a) && !read_only_via(e) ? OWN_BORROW_MUT : OWN_BORROW;
            edit_replace(e->first, fmt("%s_sub", slice_name(t)));
        } else if (a && a->kind == TY_ARRAY) {
            t = type_new(TY_SLICE);
            t->base = a->base;
            t->own = a->base->is_const || read_only_via(e) ? OWN_BORROW : OWN_BORROW_MUT;
            edit_replace(e->first, fmt("%s_sub", slice_name(t)));
            edit_pre(e->a->pf, fmt("PC_ARR(%s, ", slice_name(t)));
            edit_post(e->a->pl, ")");
        } else {
            error_node(e, "subslice() of %s", type_pc(a));
            diag_label("only a slice or an array has a subslice");
            t = type_new(TY_UNKNOWN);
            break;
        }
        slice_use(t, fn ? fn->first : e->first);
        if (pure(e->a) && pure(e->b) && pure(e->c)) {
            /* in line when its operands can be read twice (pecc inlines no
             * _sub, a call returning a struct): the check, then the slice */
            edit_skip_pieces(e->first, e->last, pieces(
                piece_text("("), copy_sub_check(e), piece_text(fmt("(%s){ ", slice_name(t))), copy_ptr(e),
                piece_text(", "), piece_range(e->c->pf, e->c->pl), piece_text(" })"), NULL));
            break;
        }
        edit_pre(e->last, fmt(", %s", where(e->first)));
        break;
    }
    case N_COPY:
        copy_lower(e);
        t = t_void;
        break;
    case N_SEARCH:
        t = search_builtin(e);
        break;
    case N_SATURATE:
        t = saturate_builtin(e);
        break;
    case N_ATOMIC:
        t = atomic_builtin(e);
        break;
    case N_SYNC:
        t = sync_builtin(e);
        break;
    case N_SPAWN:
        t = spawn_builtin(e);
        break;
    case N_SHARE:
        t = share_builtin(e);
        break;
    case N_FROM_RAW: {
        /* from_raw(p, n): the n values at the raw pointer p as a slice,
         * a borrow (mut unless p points at const); unsafe only: nothing
         * checks that they are there (4.1, 4.4) */
        struct type *p = expr(e->a);
        expr(e->b);
        need_unsafe(e, "from_raw()", "nothing checks the pointer and the count", NULL);
        if (!p || p->kind != TY_PTR || !p->base || p->base->kind == TY_VOID || p->base->kind == TY_FUNC) {
            error_node(e, "from_raw() takes a pointer to values and a count");
            diag_label("this is %s", type_pc(p));
            t = type_new(TY_UNKNOWN);
            break;
        }
        t = type_new(TY_SLICE);
        t->base = type_unqual(p->base);
        t->own = p->base->is_const ? OWN_BORROW : OWN_BORROW_MUT;
        slice_use(t, fn ? fn->first : e->first);
        /* ((pc_slice_T){ p, n }) */
        edit_replace(e->first, fmt("((%s)", slice_name(t)));
        edit_replace(e->first + 1, "{");
        edit_replace(e->last, "})");
        break;
    }
    case N_ALLOC: {
        t = type_ptr(e->type);
        t->own = OWN_OWNED;
        t->optional = true;
        if (e->pc && (type_borrows(e->type) || type_is_borrow(e->type))) {
            error_node(e, "alloc() of %s, which %s", type_pc(e->type), type_is_borrow(e->type) ? "is a borrow" : "holds borrows");
            diag_label("an owned object may outlive what it borrows");
            diag_help("keep it in a local variable");
        }
        struct piece *p = pieces(piece_text("(("), piece_range(e->tnfirst, e->tnlast),
                                 piece_text(" *)pc_alloc(sizeof("), piece_range(e->tnfirst, e->tnlast),
                                 piece_text("), 1))"), NULL);
        edit_skip_pieces(e->first, e->last, p);
        break;
    }
    case N_ALLOC_SLICE: {
        t = type_new(TY_SLICE);
        t->base = e->type;
        t->own = OWN_OWNED;
        t->optional = true;
        expr(e->b);
        not_float(e->b, "alloc_slice()'s count");
        if (e->pc && (type_borrows(e->type) || type_is_borrow(e->type))) {
            error_node(e, "alloc_slice() of %s, which %s", type_pc(e->type), type_is_borrow(e->type) ? "is a borrow" : "holds borrows");
            diag_label("an owned slice may outlive what its elements borrow");
        }
        if ((e->type->kind == TY_PTR || e->type->kind == TY_SLICE) && type_owns(e->type) && !e->type->optional &&
            e->pc) {
            struct type *o = type_copy(e->type);
            o->optional = true;
            error_node(e, "alloc_slice() of %s: its elements start NULL", type_pc(e->type));
            diag_label("an owned element is an Option");
            diag_help("write alloc_slice(%s, n), and compare an element with NULL before using it", type_pc(o));
            t = type_new(TY_UNKNOWN);
            break;
        }
        slice_use(t, fn ? fn->first : e->first);
        edit_skip(e->first, e->b->pf - 1, fmt("%s_alloc(", slice_name(t)));
        break;
    }
    }
    if (!t)
        t = type_new(TY_UNKNOWN);
    e->type = t;
    /* an atomic used as a plain value: its built-ins and the operators
     * above (atomic_ok) say what it is used for */
    if (t->atomic && e->pc && !e->atomic_ok && !unevaluated && names_place(e))
        atomic_misuse(e, NULL);
    /* a Mutex or a Condvar used as a value: lock() and the others, & and
     * the assignment above say what it is used for */
    if ((t->kind == TY_MUTEX || t->kind == TY_COND) && e->pc && !e->atomic_ok && !unevaluated &&
        names_place(e))
        sync_misuse(e, NULL);
    /* a union member read (PERSONALC.md 4.1) */
    if (e->kind == N_MEMBER && e->pc && !e->in_unsafe && !union_read_ok(e)) {
        struct type *b = e->a->type;
        if (b && !strcmp(e->op, "->") && b->kind == TY_PTR)
            b = b->base;
        const struct field *f = type_field(b, e->name);
        if (b && (b->kind == TY_UNION || (f && f->in_union))) {
            error_node(e, "reading the union member '%s' outside unsafe { }", e->name);
            diag_label("which member holds a value is not checked");
            diag_help("read it inside unsafe { }, or use a struct with a tag");
        }
    }
    return t;
}

/* --- initializers of what holds a Mutex or a Condvar (PERSONALC.md 5.3) -----------------------
 * A Mutex and a Condvar start zeroed, unlocked and ready: an element of { }
 * lands in one only as { 0 } or { }. Where an element lands is C's: in
 * order, or from a designator .f or [N] on. Braces left out around a part
 * that holds one (or before one), a designator of more than one step there,
 * and any initializer but { 0 } of a struct with an anonymous member that
 * holds one are refused: where the elements land would not be followed. */

static bool zero_list(const struct node *in)
{
    return in->kind == N_INIT && (in->nlist == 0 || (in->nlist == 1 && !in->list[0]->ndesig &&
                                                     in->list[0]->kind == N_NUM &&
                                                     is_null_const(in->list[0])));
}

/* the member a designator of one step names (a field's index, or a decimal
 * [N]), or -1 */
static long desig_at(const struct type *t, const struct node *el)
{
    const struct tok *d = &toks[el->desig];
    if (el->ndesig != 1)
        return -1;
    if (is_p(d, ".") && t->kind != TY_ARRAY && t->tag) {
        for (int i = 0; i < t->tag->nfields; i++)
            if (t->tag->fields[i].name == d[1].text)
                return i;
        return -1;
    }
    if (!is_p(d, "[") || t->kind != TY_ARRAY || d[1].kind != T_NUM || !is_p(&d[2], "]"))
        return -1;
    long v = 0;
    for (const char *p = d[1].text; *p; p++) {
        if (*p < '0' || *p > '9' || v > 1 << 24 || (p == d[1].text && *p == '0' && p[1]))
            return -1;
        v = v * 10 + (*p - '0');
    }
    return v;
}

static void init_sync(const struct type *t, struct node *in, bool top)
{
    const char *held = type_sync_held(t);
    if (!held || !in || in->kind != N_INIT || zero_list(in))
        return;
    if (t->kind == TY_MUTEX || t->kind == TY_COND) {
        error_node(in, "a %s starts zeroed", t->kind == TY_MUTEX ? "Mutex" : "Condvar");
        diag_label("%s", t->kind == TY_MUTEX ? "given values here, not under lock()"
                                             : "its state would be given these values");
        diag_help("write %s%s", top ? "= { 0 }, or nothing" : "{ 0 }, or leave it out",
                  t->kind == TY_MUTEX ? "; give the value its first contents under lock()" : "");
        return;
    }
    if (t->tag && t->tag->flat) {
        error_node(in, "an initializer of %s, which has an anonymous member and holds %s", type_pc(t), held);
        diag_label("where its elements land is not followed");
        diag_help("write { 0 } and set the fields after it: a Mutex and a Condvar start zeroed");
        return;
    }
    long n = t->kind == TY_ARRAY ? t->arrlen : t->tag ? t->tag->nfields : 0;
    long at = 0;
    for (int i = 0; i < in->nlist; i++, at++) {
        struct node *el = in->list[i];
        if (el->ndesig && (at = desig_at(t, el)) < 0) {
            error_at(&toks[el->desig], "a designator pecc does not follow, in an initializer of %s",
                     type_pc(t));
            diag_label("what holds %s is initialized through designators of one step, .f or [N]", held);
            diag_help("write the steps as braces: .a = { .b = ... }");
            return;
        }
        if ((n >= 0 && at >= n) || (t->kind == TY_UNION && at > 0 && !el->ndesig))
            return;
        const struct type *et = t->kind == TY_ARRAY ? t->base : t->tag->fields[at].type;
        if (el->kind == N_INIT) {
            init_sync(et, el, false);
            continue;
        }
        bool aggregate = et->kind == TY_STRUCT || et->kind == TY_UNION || et->kind == TY_ARRAY ||
                         et->kind == TY_MUTEX || et->kind == TY_COND;
        if (!aggregate || (el->type && type_same(el->type, et)) || (et->kind == TY_ARRAY && el->kind == N_STR))
            continue;           /* one value for one member (a copy is sync_copy's) */
        /* braces left out: the elements from here fill et's members, as
         * many as it has, and where the others land is not followed */
        bool later = t->kind == TY_ARRAY;
        for (long j = at + 1; !later && j < n; j++)
            later = type_sync_held(t->tag->fields[j].type) != NULL;
        if (type_sync_held(et) || later) {
            error_node(el, "braces left out in an initializer of %s, which holds %s", type_pc(t), held);
            diag_label("%s starts here without its braces", type_pc(et));
            diag_help("write the braces of each struct and array in it, as in { 1, { 0 } }: then no "
                      "element lands in a lock");
        }
        return;
    }
}

/* --- initializers of what owns something (PERSONALC.md 4.2) -----------------------------------
 * Each element of { } that lands in an owned or shared member is converted
 * to it, as a value given to an owned variable is: moved in (move(), a
 * call, an allocation) or NULL, never a copy or a borrow. Where an element
 * lands is C's, followed as for a Mutex (init_sync): braces left out
 * around a part that owns, and a designator of more than one step, are
 * refused. */
/* a borrowing struct's borrows that are not Option, at any depth: each is
 * given a value where the struct is made (4.3), zeroed memory being none */
static bool borrow_required(const struct type *t)
{
    if (!t || t->kind != TY_STRUCT || !t->tag || !t->tag->complete)
        return false;
    for (int i = 0; i < t->tag->nfields; i++) {
        const struct type *f = t->tag->fields[i].type;
        if ((type_is_borrow(f) && !f->optional && !f->guard) || borrow_required(f))
            return true;
    }
    return false;
}

/* a function pointer among a struct's fields or an array's elements, at
 * any depth: what goes into one is checked as an assignment's value (4.1) */
static bool has_func_ptr(const struct type *t)
{
    while (t && t->kind == TY_ARRAY)
        t = t->base;
    for (int i = 0; t && t->kind == TY_STRUCT && t->tag && i < t->tag->nfields; i++)
        if (has_func_ptr(t->tag->fields[i].type))
            return true;
    return t && type_is_func_ptr(t);
}

/* { p, 5 } or { 5 } where a borrow, an owner or a function pointer is wanted:
 * C fills a slice's parts, or takes the one value, and no check sees them.
 * { 0 } is NULL. Refused: true */
static bool in_braces(const struct type *t, const struct node *in)
{
    bool followed = t->kind == TY_SLICE || t->guard || (t->kind == TY_PTR && t->own != OWN_NONE) || type_is_func_ptr(t);
    if (in->kind != N_INIT || !followed)
        return false;
    bool null = in->nlist == 0 || (in->nlist == 1 && is_null_const(in->list[0]));
    if (null && (t->optional || type_is_func_ptr(t)))
        return false;
    error_node(in, "%s is not made from { }", type_pc(t));
    diag_help("only a struct, a union or an array is made from { }");
    return true;
}

/* an initializer whose elements init_owned converts */
static bool init_checked(const struct type *t)
{
    return t && (is_owned(t) || type_borrows(t) || has_func_ptr(t));
}

/* --- floats in initializers (4.9) --------------------------------------------------------------
 * Each element of { } that lands in an integer is converted to it; where
 * it lands is followed as init_owned follows it, and an element that is
 * not followed is refused when it is a float and an integer may take it. */
static bool float_in(const struct node *in, int from)
{
    if (in->kind != N_INIT)
        return is_float(in->type) || untracked(in->type);
    for (int i = from; i < in->nlist; i++)
        if (float_in(in->list[i], 0))
            return true;
    return false;
}

static bool int_in(const struct type *t, int depth)
{
    while (t && t->kind == TY_ARRAY)
        t = t->base;
    if (t && (t->kind == TY_STRUCT || t->kind == TY_UNION) && t->tag) {
        for (int i = 0; i < t->tag->nfields; i++)
            if (depth > 8 || int_in(t->tag->fields[i].type, depth + 1))
                return true;
        return false;
    }
    return t && (t->kind == TY_INT || t->kind == TY_ENUM);
}

static void init_floats(const struct type *t, struct node *in, const char *what)
{
    if (!t || in->kind != N_INIT || !in->pc || in->in_unsafe || !float_in(in, 0))
        return;
    bool arr = t->kind == TY_ARRAY;
    if (!arr && ((t->kind != TY_STRUCT && t->kind != TY_UNION) || !t->tag)) {
        if (in->list[0]->kind == N_INIT)
            init_floats(t, in->list[0], what);
        else
            float_int(t, in->list[0], what);    /* int i = { x } */
        return;
    }
    if (!int_in(t, 0))
        return;
    long n = arr ? t->arrlen : t->tag->nfields, at = 0;
    for (int i = 0; i < in->nlist; i++, at++) {
        struct node *el = in->list[i];
        bool followed = !el->ndesig ? arr || !t->tag->flat : (at = desig_at(t, el)) >= 0;
        if (followed && n >= 0 && at >= n)
            return;                             /* (too many: C says so) */
        const struct type *et = !followed ? NULL : arr ? t->base : t->tag->fields[at].type;
        if (et && el->kind == N_INIT) {
            init_floats(et, el, what);
            continue;
        }
        bool parts = et && (et->kind == TY_STRUCT || et->kind == TY_UNION || et->kind == TY_ARRAY);
        if (!et || (parts && !(el->type && type_same(el->type, et)) && el->kind != N_STR)) {
            if (float_in(in, i)) {
                error_node(el, "where this value and those after it land in %s is not followed", what);
                diag_label("%s", et ? fmt("%s starts here without its braces", type_pc(et)) : "from here on");
                diag_help("one of them is a float, which an integer may not hold: write the braces of each struct "
                          "and array, and designators of one step, .f or [N]");
            }
            return;
        }
        float_int(et, el, arr ? fmt("an element of %s", what) : fmt("field '%s' of %s", t->tag->fields[at].name, what));
    }
}

static void init_owned(const struct type *t, struct node *in, const char *what)
{
    if (in && in->kind == N_INIT && t && t->kind == TY_STRUCT && t->tag && borrow_required(t) &&
        zero_list(in) && in->pc) {
        error_node(in, "%s is made without its borrows", what);
        diag_label("{ 0 } makes them NULL, and a borrow is never NULL");
        diag_help("give each borrow field its value here: { .field = &x, ... }");
        return;
    }
    if (!in || in->kind != N_INIT || !t || t->kind == TY_UNION || zero_list(in))
        return;                         /* { 0 }: all of it zeroed, every owned part NULL */
    if (t->kind != TY_ARRAY && (t->kind != TY_STRUCT || !t->tag))
        return;
    if (t->tag && t->tag->flat) {
        error_node(in, "an initializer of %s, which has an anonymous member and owns, borrows or holds a function pointer", type_pc(t));
        diag_label("where its elements land is not followed");
        diag_help("write { 0 } and assign the fields after it");
        return;
    }
    long n = t->kind == TY_ARRAY ? t->arrlen : t->tag->nfields;
    long at = 0;
    bool *given = t->kind == TY_ARRAY ? NULL : xalloc((size_t)n + 1);     /* a borrowing struct's fields given a value */
    for (int i = 0; i < in->nlist; i++, at++) {
        struct node *el = in->list[i];
        if (el->ndesig && (at = desig_at(t, el)) < 0) {
            error_at(&toks[el->desig], "a designator pecc does not follow, in an initializer of %s", type_pc(t));
            diag_label("what owns or borrows something is initialized through designators of one step, .f or [N]");
            diag_help("write the steps as braces: .a = { .b = ... }");
            return;
        }
        if (n >= 0 && at >= n)
            break;
        if (given)
            given[at] = true;
        const struct type *et = t->kind == TY_ARRAY ? t->base : t->tag->fields[at].type;
        if (!type_owns(et) && !type_is_borrow(et) && !type_borrows(et) && !has_func_ptr(et))
            continue;
        const char *to = t->kind == TY_ARRAY ? fmt("an element of %s", what) :
                         fmt("field '%s' of %s", t->tag->fields[at].name, what);
        if (el->kind == N_INIT) {
            if (!in_braces(et, el))
                init_owned(et, el, to);
            continue;
        }
        bool aggregate = et->kind == TY_STRUCT || et->kind == TY_ARRAY;
        if (aggregate && !(el->type && type_same(el->type, et))) {
            error_node(el, "braces left out in an initializer of %s, which owns something", type_pc(t));
            diag_label("%s starts here without its braces", type_pc(et));
            diag_help("write the braces of each struct and array in it, as in { 1, { 0 } }");
            return;
        }
        convert((struct type *)et, el, CV_VALUE, to);
    }
    if (t->kind == TY_STRUCT && borrow_required(t) && in->pc)
        for (int f = 0; f < t->tag->nfields; f++) {
            const struct type *ft = t->tag->fields[f].type;
            if (!given[f] && ((type_is_borrow(ft) && !ft->optional && !ft->guard) || borrow_required(ft))) {
                error_node(in, "%s is made without its borrow '%s'", what, t->tag->fields[f].name);
                diag_label("a field left out is zero, and a borrow is never NULL");
                diag_help("give it its value here: .%s = ...", t->tag->fields[f].name);
                break;
            }
        }
}

/* The lengths of a declaration's arrays that are not constant (x: one, or
 * several joined by the parser's commas), checked as any expression is, then
 * made sure to be lengths: a negative one, or more than 1 MiB an array, would
 * put it outside the stack. pc_bN is how many elements an array may still ask
 * for, N from first on for the declaration's names in turn: a length is that of
 * the last name before it. */
enum { VLA_BYTES = 1 << 20 };
static void array_lengths(struct node *x, const struct node *d, int first, bool *used)
{
    if (x->kind == N_COMMA && !x->op) {
        x->type = t_void;
        array_lengths(x->a, d, first, used);
        array_lengths(x->b, d, first, used);
        return;
    }
    full_expr(x, false, true, true);
    if (x->in_unsafe)
        return;
    int k = ++ntemp, at = 0;
    while (at + 1 < d->nlist && d->list[at + 1]->sym->tok < x->first)
        at++;
    int budget = first + at;
    used[at] = true;
    edit_pre(x->pf, fmt("({ pc_size pc_k%d = (", k));
    edit_post(x->pl, fmt("); pc_k%d <= pc_b%d ? (void)0 : pc_fail(%s, \"the length of an array\", pc_k%d, pc_b%d); "
                         "pc_b%d /= pc_k%d ? pc_k%d : 1; pc_k%d; })", k, budget, where(x->first), k, budget, budget, k, k, k));
}

static void local_decl(struct node *d)
{
    if (d->a) {
        int budget = ntemp + 1;
        ntemp += d->nlist;
        bool *used = xalloc((size_t)d->nlist * sizeof *used);
        array_lengths(d->a, d, budget, used);
        for (int i = 0; i < d->nlist; i++) {
            /* elements of a type with no name in C are taken to be 4 KiB */
            const struct type *e = d->list[i]->type;
            long n = 1;
            for (; e->kind == TY_ARRAY; e = e->base)
                n *= e->arrlen > 0 ? e->arrlen : 1;
            bool named = e->tdname || !e->tag || e->tag->name;
            if (used[i])
                edit_pre(d->first, fmt("pc_size pc_b%d = %d / (sizeof(%s) * %ld); ", budget + i, VLA_BYTES,
                                       named ? type_c(e, NULL) : "char[4096]", n));
        }
    }
    for (int i = 0; i < d->nlist; i++) {
        struct node *v = d->list[i];
        struct type *t = v->type;
        bool guard = t && t->guard && v->sym && !v->sym->is_static;
        if (v->sym && is_owned(t) && v->sym->kind == S_VAR && !v->sym->is_static) {
            edit_pre(d->first, fmt("__attribute__((cleanup(%s))) ", release_fn(t)));
            sym_add(&owned_vars, &nowned, v->sym);
            /* without a value it holds nothing (NULL, zeros), so the release
             * at the end of its scope releases nothing; flow.c refuses a use
             * before the first value */
            if (!v->a)
                edit_post(v->last, " = {0}");
        } else if (v->sym && v->sym->kind == S_VAR && !v->sym->is_static && !v->a &&
                   (!d->in_unsafe || type_sync_held(t))) {
            /* a local declared without a value starts zeroed (a Mutex or a
             * Condvar: unlocked, ready): nothing reads what the stack held
             * before (4.1). Inside unsafe { } (its scope ends there) it is
             * left as C leaves it, its uses that code's to check. One of
             * variable length takes no initializer: memset after its
             * declaration */
            if (type_has_vla(t))
                edit_post(d->last, fmt(" memset(%s, 0, sizeof %s);", v->sym->name, v->sym->name));
            else
                edit_post(v->last, " = {0}");
        }
        /* goto and case do not jump past a local's declaration to where it
         * is used: it would hold what the stack held (local_uses) */
        if (v->sym && v->sym->kind == S_VAR && !v->sym->is_static && !is_owned(t) && !guard &&
            !type_sync_held(t))
            sym_add(&plain_vars, &nplain, v->sym);
        /* a guard and what starts zeroed are not jumped into either: the
         * cleanup would let go of a lock never taken */
        if (v->sym && !v->sym->is_static && !is_owned(t) && (guard || type_sync_held(t)))
            sym_add(&owned_vars, &nowned, v->sym);
        if (t && t->kind == TY_SLICE)
            slice_use(t, fn->first);
        if (guard && !v->a) {
            error_at(&toks[v->sym->tok], "a LockGuard is made by lock()");
            diag_label("'%s' is declared without one", v->sym->name);
            diag_help("LockGuard<%s> %s = lock(m);", type_pc(t->base), v->sym->name);
        }
        if (v->sym && v->sym->kind == S_VAR && d->pc && !d->in_unsafe && t && type_borrows(t)) {
            /* a borrowing struct (4.3): made with its borrows, where it is declared */
            if (t->kind == TY_ARRAY) {
                error_at(&toks[v->sym->tok], "an array of %s is not supported yet", type_pc(t->base));
                diag_label("its elements hold borrows");
                diag_help("keep each in a variable of its own");
            } else if (!v->a && borrow_required(t) && !v->sym->is_static) {
                error_at(&toks[v->sym->tok], "'%s' is declared without its borrows", v->sym->name);
                diag_label("%s holds borrows, which are never NULL", type_pc(t));
                diag_help("give it its value here: %s %s = { .field = &x, ... };", type_pc(t), v->sym->name);
            }
        }
        if (!v->a)
            continue;
        if (v->a->kind == N_INIT) {
            full_expr(v->a, false, false, true);
            if (t && !in_braces(t, v->a) && t->optional) {
                error_node(v->a, "%s is not made from { }", type_pc(t));
                diag_help("write NULL");
            }
            init_sync(t, v->a, true);
            init_floats(t, v->a, fmt("'%s'", v->sym->name));
            /* a struct or an array that owns something made from { }: what goes in is moved in */
            if (init_checked(t))
                init_owned(t, v->a, fmt("'%s'", v->sym->name));
            if (t && type_borrows(t))
                v->sym->borrows_from = init_origin(v->a);   /* for a return of it (4.3) */
            continue;
        }
        if (guard)
            guard_init = v->a;
        full_expr(v->a, false, true, true);
        guard_init = NULL;
        struct type *vt = v->a->type;
        if (t && t->kind == TY_UNKNOWN && t->spelling && !strcmp(t->spelling, "auto") && vt) {
            /* what the front must know of it: a double, or an integer */
            if (is_float(vt))
                t = v->sym->type = type_unqual(vt);
            else if (vt->kind == TY_INT || vt->kind == TY_ENUM || vt->kind == TY_BOOL || vt->integer) {
                t = v->sym->type = type_copy(t);
                t->integer = true;
            }
        }
        convert(t, v->a, CV_VALUE, fmt("'%s'", v->sym->name));
        struct range r;
        if (is_float(t) && float_range(v->a, &r)) {
            /* double half = n * 0.5: what n is says what half is */
            struct node x = { .kind = N_IDENT, .sym = v->sym, .type = t };
            if (float_kind(t) == 1)
                to_single(&r);
            add_float(&x, &r, true, NULL);
        }
        if (guard && v->a->kind == N_SYNC && v->a->name == K_lock && v->a->type && v->a->type->guard) {
            /* let go of the lock where the guard's scope ends */
            v->sym->guard_lock = v->a;
            edit_pre(d->first, fmt("__attribute__((cleanup(%s_unlock))) ", v->a->list[0]->type->spelling));
        } else if ((type_is_borrow(t) || type_borrows(t)) && !guard) {
            v->sym->borrows_from = v->a->kind == N_COMPLIT ? init_origin(v->a->a)
                                                           : expr_root(v->a);   /* for a return of it (4.3) */
        }
    }
}

static void stmt1(struct node *s)
{
    if (!s)
        return;
    int scope = nknown;     /* what a statement learns inside it is forgotten after it */
    switch (s->kind) {
    case N_BLOCK:
        for (int i = 0; i < s->nlist; i++)
            stmt(s->list[i]);
        nknown = scope;
        break;
    case N_UNSAFE:
        stmt(s->a);
        break;
    case N_DECL:
        local_decl(s);
        break;
    case N_EXPR:
        full_expr(s->a, false, true, true);
        if (s != stmtexpr_value)
            unkept(s->a);
        break;
    case N_IF: {
        /* the condition is evaluated on every path: what it checks holds in
         * both branches and after them; what a branch learns, only in it */
        full_expr(s->a, true, true, true);
        int after_cond = nknown;
        cond_facts(s->a, true, s->a);
        stmt(s->b);
        nknown = after_cond;
        cond_facts(s->a, false, s->a);
        stmt(s->c);
        nknown = after_cond;
        /* if (i >= len(s)) return ...;  then i < len(s) after it */
        if (!s->c && !completes(s->b))
            cond_facts(s->a, false, s->a);
        break;
    }
    case N_WHILE:
        /* only what the loop does not change holds on every turn */
        kill_changed(s);
        full_expr(s->a, true, true, true);
        cond_facts(s->a, true, s->a);
        stmt(s->b);
        nknown = scope;
        break;
    case N_DO:
        kill_changed(s);
        stmt(s->b);
        nknown = scope;         /* (a continue in the body comes here before the rest of it) */
        full_expr(s->a, true, true, false);
        nknown = scope;
        break;
    case N_SWITCH:
        full_expr(s->a, false, true, true);
        stmt(s->b);
        nknown = scope;
        break;
    case N_FOR: {
        bool decl = s->a && s->a->kind == N_DECL, vla = decl && s->a->a && !s->a->in_unsafe;
        for (int i = 0; decl && i < s->a->nlist; i++)
            vla |= !s->a->in_unsafe && type_has_vla(s->a->list[i]->type);
        if (decl)
            local_decl(s->a);
        else
            full_expr(s->a, false, true, true), unkept(s->a);
        if (vla) {
            /* what makes and zeroes it are statements: { T v[n]; ... for (; cond; step) body } */
            edit_replace(s->first, "{");
            edit_replace(s->first + 1, "");
            edit_post(s->a->last, " for (;");
        }
        kill_changed(s);
        if (s->b)
            full_expr(s->b, true, true, true);
        /* the step runs after the body: nothing the condition checked is
         * known there */
        known_off++;
        full_expr(s->c, false, false, false);
        unkept(s->c);
        known_off--;
        cond_facts(s->b, true, s->b);
        struct proven p;
        bool pr = s->pc && nproven < 64 && for_proves(s, &p);
        if (pr)
            proven[nproven++] = p;
        stmt(s->d);
        if (pr)
            nproven--;
        if (vla)
            edit_post(s->last, " }");
        nknown = scope;
        break;
    }
    case N_CASE:
        kill_all();         /* reached from the switch: what held before it is not known here */
        expr(s->a);
        expr(s->c);
        stmt(s->b);
        break;
    case N_DEFAULT:
        kill_all();
        stmt(s->b);
        break;
    case N_LABEL:
        kill_all();         /* reached by a goto from anywhere */
        stmt(s->a);
        break;
    case N_GOTO:
        if (s->a) {
            need_unsafe(s, "goto *", "where it jumps is not checked", NULL);
            full_expr(s->a, false, false, false);
        }
        break;
    case N_RETURN: {
        struct type *rt = fn->type->kind == TY_FUNC ? fn->type->base : NULL;
        if (fn->sym->noreturn && s->pc) {
            error_at(&toks[s->first], "a return from a function that does not return");
            diag_label("'%s' is declared so: its callers' code ends at the call", fn->sym->name);
            diag_help("leave out _Noreturn, or end in a call that does not return");
        }
        if (!s->a && s->pc && rt && rt->kind != TY_VOID) {
            error_at(&toks[s->first], "a return without a value");
            diag_label("'%s' returns %s", fn->sym->name, type_pc(rt));
            diag_help("the caller would read what a register held: return a value");
        }
        if (!s->a)
            break;
        int start = full_start();
        bool pushed = nfulls < 32;
        if (pushed)
            fulls[nfulls++] = s->a;
        else
            known_off++;
        struct type *a = expr(s->a);
        if (pushed)
            nfulls--;
        else
            known_off--;
        full_end(s->a, start, true, false);
        if (!rt)
            break;
        struct node *x = unparen(s->a);
        bool sync_local = a && (a->kind == TY_STRUCT || a->kind == TY_UNION) && type_sync_held(a) &&
                          type_same(a, rt);
        if (((is_owned(rt) && is_owned(a) && a->kind != TY_ARRAY) || sync_local) && is_local_var(x)) {
            /* `return x`: x moves to the caller (one holding a lock too: never copied) */
            x->implicit_move = true;
            edit_pre(s->a->pf, "PC_TAKE(");
            edit_post(s->a->pl, ")");
        } else if (type_borrows(rt) && is_local_var(x) && a && type_same(a, rt)) {
            /* a borrowing struct returned whole: its scope ends here, so no
             * copy of a borrow mut is left behind; its borrows checked below */
        } else {
            convert(rt, s->a, CV_VALUE, "the return value");
        }
        /* a borrow returned: of the borrowed parameter (followed through
         * the local borrows taken of it); NULL is none; unsafe is trusted */
        if (type_borrows(rt) && s->pc && !s->in_unsafe) {
            /* a borrowing struct returned: every borrow in it of the borrowed parameter */
            struct sym *r = x->kind == N_INIT || x->kind == N_COMPLIT ? init_origin(x) : borrow_origin(s->a);
            if (!r || !r->is_param || !type_is_borrow(r->type)) {
                error_node(s->a, "%s is returned only with borrows of the borrowed parameter", type_pc(rt));
                diag_label("a borrow in it would outlive what it borrows");
                diag_help("make it of the borrowed parameter (or of parts of it) only");
            }
        }
        if (type_is_borrow(rt) && s->pc && !s->in_unsafe && !is_null_const(s->a)) {
            struct sym *r = borrow_origin(s->a);
            if (r && r->type && r->type->guard) {
                error_node(s->a, "this borrows what the LockGuard '%s' holds", r->name);
                diag_label("returned, it would outlive the lock");
                diag_help("return a copy of the value, or lock in the caller");
            } else if (!r || !r->is_param || !type_is_borrow(r->type)) {
                /* an owned or shared parameter is released where the function ends */
                error_node(s->a, "a borrow is returned only of the borrowed parameter");
                diag_label("this one would outlive what it borrows");
                diag_help("return the borrowed parameter (or a part of it), or return an owned value");
            }
        }
        break;
    }
    case N_ASM:
        need_unsafe(s, "asm", NULL, NULL);
        kill_changed(s);
        break;
    default:
        break;
    }
}

/* the variables goto and case do not jump into: owned ones, LockGuards, and
 * those that hold a Mutex or a Condvar */
static const char *jumped_kind(const struct sym *v)
{
    return v->type->kind == TY_PTR && v->type->own == OWN_SHARED ? "shared variable" :
           is_owned(v->type) ? "owned variable" : v->type->guard ? "LockGuard" : "variable";
}

/* a local named from token `from` to the end of its scope: a jump to `from`
 * past its declaration would let that use read what the stack held (its
 * name, so a shadowing local counts too: refused, not missed) */
static bool local_uses(const struct sym *v, int from)
{
    for (int i = from; i <= v->scope_end && i < ntoks; i++)
        if (toks[i].kind == T_IDENT && (toks[i].text == v->name || !strcmp(toks[i].text, v->name)) &&
            !(i > 0 && toks[i - 1].kind == T_PUNCT &&
              (!strcmp(toks[i - 1].text, ".") || !strcmp(toks[i - 1].text, "->"))))
            return true;
    return false;
}

static void jump_past(const struct tok *at, const char *what, const struct sym *v)
{
    error_at(at, "%s jumps past the declaration of '%s', which is used after it", what, v->name);
    diag_label("jumps from here");
    note_at(&toks[v->tok], "'%s' is declared here: the jump skips the value it starts with", v->name);
    diag_help("move the declaration before the jump, or put it and its uses in a block of their own");
}

/* PERSONALC.md 4.2: goto may not jump into the scope of an owned variable */
static void goto_rule(struct node *f)
{
    for (int g = 0; g < f->ngotos; g++) {
        struct node *go = f->gotos[g];
        struct node *label = NULL;
        for (int l = 0; l < f->nlabels; l++)
            if (f->labels[l]->name == go->name)
                label = f->labels[l];
        go->target = label;
        if (!label)
            continue;
        for (int i = 0; i < nowned; i++) {
            struct sym *v = owned_vars[i];
            bool label_in = label->first > v->tok && label->first <= v->scope_end;
            bool goto_in = go->first > v->tok && go->first <= v->scope_end;
            if (label_in && !goto_in) {
                error_at(&toks[go->first], "goto %s jumps into the scope of the %s '%s'",
                         go->name, jumped_kind(v), v->name);
                diag_label("jumps from here, past the declaration");
                note_at(&toks[v->tok], "'%s' is declared here", v->name);
                diag_help("move the label before the declaration, or put the declaration in a block "
                          "of its own");
            }
        }
        for (int i = 0; i < nplain; i++) {
            struct sym *v = plain_vars[i];
            bool label_in = label->first > v->tok && label->first <= v->scope_end;
            bool goto_in = go->first > v->tok && go->first <= v->scope_end;
            if (label_in && !goto_in && local_uses(v, label->first))
                jump_past(&toks[go->first], fmt("goto %s", go->name), v);
        }
    }
}

static void case_rule(struct node *s)
{
    if (!s)
        return;
    if ((s->kind == N_CASE || s->kind == N_DEFAULT) && s->target) {
        for (int i = 0; i < nowned; i++) {
            struct sym *v = owned_vars[i];
            bool in = s->first > v->tok && s->first <= v->scope_end;
            bool sw = s->target->first > v->tok && s->target->first <= v->scope_end;
            if (in && !sw) {
                error_at(&toks[s->first], "this case label jumps into the scope of the %s '%s'",
                         jumped_kind(v), v->name);
                note_at(&toks[v->tok], "'%s' is declared here", v->name);
                diag_help("put the case's statements in braces: case N: { ... }");
            }
        }
        for (int i = 0; i < nplain; i++) {
            struct sym *v = plain_vars[i];
            bool in = s->first > v->tok && s->first <= v->scope_end;
            bool sw = s->target->first > v->tok && s->target->first <= v->scope_end;
            if (in && !sw && local_uses(v, s->first))
                jump_past(&toks[s->first], "this case label", v);
        }
    }
    case_rule(s->a);
    case_rule(s->b);
    case_rule(s->c);
    case_rule(s->d);
    for (int i = 0; i < s->nlist; i++)
        case_rule(s->list[i]);
}

void check_reset(void)
{
    fn = change_ok = guard_init = NULL;
    ended = NULL;
    ntemp = nproven = nowned = nplain = unevaluated = 0;
    nknown = known_off = nmade = cond_ctx = nfulls = 0;
}

void check_unit(void)
{
    t_int = type_new(TY_INT);
    t_int->spelling = "int";
    t_long = type_new(TY_INT);
    t_long->spelling = "long";
    t_size = type_new(TY_INT);
    t_size->spelling = "unsigned long";
    t_size->is_unsigned = true;
    t_void = type_new(TY_VOID);
    t_void->spelling = "void";
    t_char = type_new(TY_INT);
    t_char->spelling = "char";
    t_cchar = type_copy(t_char);          /* a string literal's elements: never written */
    t_cchar->is_const = true;
    for (int u = 0; u < nunit; u++) {
        struct node *n = unit[u];
        if (!n->pc)
            continue;
        if (n->kind == N_FUNC) {
            fn = n;
            nowned = nplain = 0;
            nproven = 0;
            nknown = nmade = nfulls = cond_ctx = known_off = unevaluated = 0;
            for (int i = 0; i < n->nparams; i++) {
                struct sym *p = n->params[i]->sym;
                if (is_owned(p->type))
                    sym_add(&owned_vars, &nowned, p);
                if (p->type->kind == TY_SLICE)
                    slice_use(p->type, n->first);
            }
            if (n->body) {
                escapes_scan(n->body, false);
                stmt(n->body);
                goto_rule(n);
                case_rule(n->body);
                flow_function(n);
            }
            fn = NULL;
        } else if (n->kind == N_DECL) {
            for (int i = 0; i < n->nlist; i++) {
                struct node *v = n->list[i];
                if (v->type && v->type->kind == TY_SLICE)
                    slice_use(v->type, n->first);
                if (v->a)
                    expr(v->a);
                if (v->a && v->a->kind == N_INIT)
                    init_sync(v->type, v->a, true);
                if (v->a && v->type && v->a->kind == N_INIT)
                    init_floats(v->type, v->a, fmt("'%s'", v->sym->name));
                else if (v->a && v->type)
                    float_int(v->type, v->a, fmt("'%s'", v->sym->name));
                /* a global's function pointers checked as a local's (4.1):
                 * a const table of them is read, and called through, anywhere */
                if (v->a && v->type && in_braces(v->type, v->a))
                    continue;
                if (v->a && v->a->kind == N_INIT && v->sym && has_func_ptr(v->type))
                    init_owned(v->type, v->a, fmt("'%s'", v->sym->name));
                else if (v->a && v->sym && type_is_func_ptr(v->type))
                    convert(v->type, v->a, CV_VALUE, fmt("'%s'", v->sym->name));
            }
        }
    }
}
