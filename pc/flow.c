/* The second check (pc.h): the rules that follow control flow through a
 * function, after check.c has typed it.
 *
 *   moves     an owned or shared variable (or one holding a lock) moved,
 *             released or not yet assigned is not used until it is
 *             assigned again, on any path (PERSONALC.md 4.2, 4.6)
 *   NULL      an optional variable is used where NULL is not allowed only
 *             where every path has compared it with NULL (4.5)
 *   borrows   while a borrow variable lasts (to the end of its scope) what
 *             it borrows is not moved, released or written, and not used at
 *             all while the borrow is `borrow mut`; a call is not lent the
 *             same value twice when once is `borrow mut` (4.3); a LockGuard
 *             borrows what its Mutex is in, and is a borrow mut of the value
 *   deadlocks what one function shows (5.6): lock(m) while a guard of the
 *             same m is held, wait(cv, g) while another guard is held, and
 *             join(t) (or t joined where its scope ends) under a guard
 *
 * Each variable has four bits per point of the program: maybe moved,
 * maybe unassigned, maybe NULL, maybe holding (a guard its lock, a Thread
 * variable a thread). Paths join by or. Loops and labels keep what reaches
 * them from below (node->back); the function is walked again until those
 * stop changing, quietly, then once more reporting. */
#include "pc.h"

#include <stdlib.h>
#include <string.h>

enum { F_MOVED = 1, F_NULL = 2, F_UNSET = 4, F_HELD = 8 };

struct flowstate {
    bool reach;
    unsigned char v[];
};

static struct node *cur_fn;
static int nvars;
static struct sym **vars;
static int *moved_at;           /* where each was last moved (a token) */
static const char **moved_how;
static bool changed;

static struct flowstate *st_new(bool reach)
{
    struct flowstate *s = xalloc(sizeof *s + (size_t)nvars + 1);
    s->reach = reach;
    return s;
}

static struct flowstate *st_dup(const struct flowstate *s)
{
    struct flowstate *d = st_new(s->reach);
    memcpy(d->v, s->v, (size_t)nvars);
    return d;
}

static void st_set(struct flowstate *d, const struct flowstate *s)
{
    d->reach = s->reach;
    memcpy(d->v, s->v, (size_t)nvars);
}

/* d |= s; true if d changed */
static bool st_join(struct flowstate *d, const struct flowstate *s)
{
    if (!s->reach)
        return false;
    if (!d->reach) {
        st_set(d, s);
        return true;
    }
    bool ch = false;
    for (int i = 0; i < nvars; i++)
        if ((d->v[i] | s->v[i]) != d->v[i]) {
            d->v[i] |= s->v[i];
            ch = true;
        }
    return ch;
}

static struct flowstate *back_of(struct node *n)
{
    if (!n->back)
        n->back = st_new(false);
    return n->back;
}

/* --- borrows: lexical ------------------------------------------------------------ */
struct borrow { struct sym *root, *by; bool mut, seen; int tok; };
static struct borrow *borrows;
static int nborrows, cborrows;

/* (as many as there are: one left out would be a borrow nobody checks) */
static void borrow_add(struct sym *root, struct sym *by, bool mut, int tok)
{
    if (root == by)
        return;
    if (nborrows == cborrows) {
        cborrows = cborrows ? 2 * cborrows : 32;
        borrows = realloc(borrows, (size_t)cborrows * sizeof *borrows);
    }
    borrows[nborrows++] = (struct borrow){ .root = root, .by = by, .mut = mut, .tok = tok };
}

enum { U_READ, U_WRITE, U_MOVE, U_MUT };

/* --- borrows: until their last use (PERSONALC.md 4.3, Rust's non-lexical
 * lifetimes) -----------------------------------------------------------------------
 * A borrow lasts while what holds it may still be used: at a point P, a
 * use of the holder later on some path from P. Every use is noted before
 * the function is walked, at the last token of the full expression it is
 * in (f(&w, &buf): w is used by the call, after &buf); a loop (or a goto
 * back) around P makes a use anywhere in it later, for a holder declared
 * before it; what borrows from the holder keeps it in use while it lasts
 * itself. A LockGuard's borrow lasts to the end of its scope, where it
 * unlocks. */
struct use_at { struct sym *s; int at, tok; };   /* at: its full expression's end; tok: the name's token */
static struct use_at *uses;
static int nuses, cuses;
struct span { int first, last; };   /* loops, and a goto back to its label */
static struct span *spans;
static int nspans, cspans;

static void note_uses(const struct node *n, int end)
{
    if (!n)
        return;
    bool statement = n->kind >= N_BLOCK;
    if (statement)
        end = -1;
    else if (end < 0)
        end = n->last;                  /* a full expression: its uses last to its end */
    if (n->kind == N_IDENT && n->sym && n->sym->kind == S_VAR) {
        if (nuses == cuses) {
            cuses = cuses ? 2 * cuses : 256;
            uses = realloc(uses, (size_t)cuses * sizeof *uses);
        }
        uses[nuses++] = (struct use_at){ n->sym, end, n->first };
    }
    if (n->kind == N_WHILE || n->kind == N_FOR || n->kind == N_DO) {
        if (nspans == cspans) {
            cspans = cspans ? 2 * cspans : 32;
            spans = realloc(spans, (size_t)cspans * sizeof *spans);
        }
        spans[nspans++] = (struct span){ n->first, n->last };
    }
    note_uses(n->a, end);
    note_uses(n->b, end);
    note_uses(n->c, end);
    note_uses(n->d, end);
    for (int i = 0; i < n->nlist; i++)
        note_uses(n->list[i], end);
}

static void note_function(struct node *fn)
{
    nuses = nspans = 0;
    note_uses(fn->body, -1);
    for (int g = 0; g < fn->ngotos; g++) {
        struct node *go = fn->gotos[g], *l = go->target;
        if (l && l->first < go->first && nspans < 1 << 20) {
            if (nspans == cspans) {
                cspans = cspans ? 2 * cspans : 32;
                spans = realloc(spans, (size_t)cspans * sizeof *spans);
            }
            spans[nspans++] = (struct span){ l->first, go->last };
        }
    }
}

/* a use of s after token p on some path (again: called for what borrows
 * from it, each once): the token of that use (of s, or of what borrows from it), its
 * scope's end for a LockGuard, or -1 when there is none */
static int used_after(const struct sym *s, int p, bool again, const struct sym **who)
{
    for (int i = 0; !again && i < nborrows; i++)
        borrows[i].seen = false;
    if (s->type && s->type->guard)
        return *who = s, s->scope_end;  /* it unlocks where its scope ends */
    for (int i = 0; i < nuses; i++) {
        if (uses[i].s != s)
            continue;
        if (uses[i].at > p)
            return *who = s, uses[i].tok;
        /* a loop (or a goto back) around p that s was declared before:
         * every use inside it can come again after p */
        for (int k = 0; k < nspans; k++)
            if (spans[k].first <= p && p <= spans[k].last && s->tok < spans[k].first &&
                uses[i].at >= spans[k].first && uses[i].at <= spans[k].last)
                return *who = s, uses[i].tok;
    }
    for (int i = 0; i < nborrows; i++) {
        if (borrows[i].root != s || borrows[i].seen)
            continue;
        borrows[i].seen = true;
        int t = used_after(borrows[i].by, p, true, who);
        if (t >= 0)
            return t;
    }
    return -1;
}

static void borrow_check(struct sym *s, int use, int tok, const struct flowstate *st)
{
    if (!st->reach)
        return;
    for (int i = nborrows - 1; i >= 0; i--) {
        struct borrow *b = &borrows[i];
        if (b->root != s)
            continue;
        const struct sym *who = b->by;
        int later = used_after(b->by, tok, false, &who);
        if (later < 0)
            continue;                   /* its last use is behind: the borrow is over */
        if (b->mut || use != U_READ) {
            const char *how = use == U_MOVE ? "moved or released" : use == U_WRITE ? "written" :
                              use == U_MUT ? "lent as borrow mut" : "used";
            error_at(&toks[tok], "'%s' is %s while '%s' borrows it%s", s->name, how,
                     b->by->name, b->mut ? " as borrow mut" : "");
            diag_label("%s here", how);
            note_at(&toks[b->tok], "'%s' borrows '%s' here", b->by->name, s->name);
            if (b->by->type && b->by->type->guard)
                note_at(&toks[later], "the LockGuard holds it until its scope ends here");
            else
                note_at(&toks[later], who == b->by ? "'%s' is used later here, so the borrow lasts until then"
                                                    : "'%s', which borrows from it, is used later here, so the borrow "
                                                      "lasts until then", who->name);
            diag_help("%s '%s' after the last use of '%s'", use == U_READ ? "use" : "change", s->name,
                      b->by->name);
            return;
        }
    }
}

/* --- places: fields of local variables (an Option field compared with NULL) ---------- */
/* entry i is a place when paths[i] is set: vars[i] its variable, paths[i]
 * the way to it ("->head", ".buf->data"); its bits are F_NULL only */
static const char **paths;

/* the variable a place starts from and the way from it; NULL if e is none */
static struct sym *place_of(const struct node *e, const char **path)
{
    if (e->kind == N_IDENT) {
        *path = "";
        return e->sym;
    }
    if (!is_place(e))
        return NULL;
    bool deref = !strcmp(e->op, ".") && e->a->kind == N_UNARY;      /* (*p).f is p->f */
    struct sym *b = place_of(deref ? e->a->a : e->a, path);
    if (b)
        *path = fmt("%s%s%s", *path, deref ? "->" : e->op, e->name);
    return b;
}

static int find_place(struct sym *b, const char *path)
{
    for (int i = 0; i < nvars; i++)
        if (paths && paths[i] && vars[i] == b && !strcmp(paths[i], path))
            return i;
    return -1;
}

/* every place of b under path (all of b's for ""): maybe NULL again */
static void places_unknown(struct sym *b, const char *path, struct flowstate *st)
{
    size_t n = strlen(path);
    for (int i = 0; i < nvars; i++)
        if (paths && paths[i] && vars[i] == b && !strncmp(paths[i], path, n))
            st->v[i] = F_NULL;
}

/* --- uses ---------------------------------------------------------------------------- */
static int var_of(const struct node *e)
{
    if (e && e->kind == N_IDENT && e->sym && e->sym->id >= 0 && e->sym->id < nvars &&
        vars[e->sym->id] == e->sym && !(paths && paths[e->sym->id]))
        return e->sym->id;
    if (e && e->kind == N_MEMBER) {
        const char *path;
        struct sym *b = place_of(e, &path);
        if (b)
            return find_place(b, path);
    }
    return -1;
}

static void use(struct node *e, struct flowstate *st)
{
    int v = var_of(e);
    if (v < 0 || !st->reach)
        return;
    if (st->v[v] & F_UNSET) {
        error_node(e, "'%s' is used before it is assigned", e->name);
        diag_label("used here before any value reaches it");
        diag_help("give it a value where it is declared, or on every way to this use");
        st->v[v] &= (unsigned char)~(F_UNSET | F_MOVED);
    } else if (st->v[v] & F_MOVED) {
        const char *how = moved_how[v] ? moved_how[v] : "moved";
        /* not after the move in the text: it came round a loop (or a goto back) */
        bool again = moved_at[v] >= 0 && e->first <= moved_at[v] + 2;
        error_node(e, "'%s' is used after it was %s", e->name, how);
        if (again) {
            diag_label("used here, after it was %s in an earlier pass of the loop", how);
            note_at(&toks[moved_at[v]], "'%s' was %s here, in the pass before", e->name, how);
        } else {
            diag_label("used here after it was %s", how);
            if (moved_at[v] >= 0)
                note_at(&toks[moved_at[v]], "'%s' was %s here", e->name, how);
        }
        if (!strcmp(how, "released"))
            diag_help("after release(%s) it may not be used until it is assigned again; release "
                      "it once", e->name);
        else if (!strcmp(how, "unlocked"))
            diag_help("its lock was let go: take it again in a LockGuard of its own, "
                      "LockGuard<T> g2 = lock(m)");
        else if (!strcmp(how, "joined"))
            diag_help("a thread is joined once: keep the value join() gave");
        else if (again)
            diag_help("assign it again before the loop comes round, move it out after the loop, "
                      "or lend it (a borrow) instead");
        else
            diag_help("assign it again before using it, or lend it (a borrow) instead of moving it");
        st->v[v] &= (unsigned char)~F_MOVED;   /* one message per move */
    }
    if (e->need_nonnull && (st->v[v] & F_NULL)) {
        const char *p = place_text(e);
        error_node(e, "'%s' may be NULL here", p);
        diag_label("used without a NULL check before it");
        diag_help("compare it with NULL first: if (%s != NULL) { ... }", p);
        st->v[v] &= (unsigned char)~F_NULL;
    }
}

static void moved(struct node *x, struct flowstate *st, int tok, const char *how)
{
    int v = var_of(x);
    if (v < 0)
        return;
    if (paths && paths[v]) {        /* an Option field moved out or released: left NULL */
        st->v[v] = F_NULL;
        return;
    }
    st->v[v] |= F_MOVED;
    st->v[v] &= (unsigned char)~F_HELD;
    moved_at[v] = tok;
    moved_how[v] = how;
}

/* --- what one function shows of a deadlock (PERSONALC.md 5.6) ---------------------------- */
static bool is_guard(int i)
{
    return !(paths && paths[i]) && vars[i]->type->guard;
}

/* a Thread variable, or an owned slice or an array of them */
static bool is_thread(int i)
{
    return !(paths && paths[i]) && (type_is_thread(vars[i]->type) || type_is_threads(vars[i]->type));
}

/* the tokens of two expressions the same, spaces aside */
static bool same_tokens(const struct node *a, const struct node *b)
{
    if (a->last - a->first != b->last - b->first)
        return false;
    for (int i = 0; i <= a->last - a->first; i++)
        if (toks[a->first + i].text != toks[b->first + i].text)
            return false;
    return true;
}

/* a guard (maybe) holding its lock, other than skip and declared before
 * the token before: its index, or -1 */
static int guard_held(const struct flowstate *st, const struct sym *skip, int before)
{
    for (int i = 0; st->reach && i < nvars; i++)
        if (is_guard(i) && (st->v[i] & F_HELD) && vars[i] != skip && vars[i]->tok < before)
            return i;
    return -1;
}

static void note_guard(int g)
{
    struct node *l = vars[g]->guard_lock;
    note_at(&toks[vars[g]->tok], "'%s' holds the lock of '%s' from here", vars[g]->name,
            l && l->nlist == 1 ? expr_text(l->list[0]) : "?");
}

/* the thread of t waited for at tok: by join() or release (any guard
 * held), or where t's scope ends (a guard declared before t: one declared
 * after it has let go already) */
static void join_check(const struct sym *t, int tok, const struct flowstate *st, bool scope_end)
{
    int g = guard_held(st, NULL, scope_end ? t->tok : 1 << 30);
    if (g < 0)
        return;
    /* an owned slice or an array of Threads: each element joined */
    bool many = type_is_threads(t->type);
    const char *who = many ? fmt("the threads in '%s' are", t->name) : fmt("'%s' is", t->name);
    if (scope_end)
        error_at(&toks[tok], "%s joined where its scope ends, while '%s' holds a lock", who, vars[g]->name);
    else
        error_at(&toks[tok], "%s joined while '%s' holds a lock", who, vars[g]->name);
    diag_label("waits here for the %s to end", many ? "threads" : "thread");
    note_guard(g);
    diag_help("%s may be waiting for that lock: unlock(%s) first, or end '%s's scope before "
              "the lock is taken", many ? "a thread" : "the thread", vars[g]->name, t->name);
}

/* lock(m) while a guard of m, written the same way, holds it */
static void relock_check(const struct node *e, const struct flowstate *st)
{
    for (int i = 0; st->reach && i < nvars; i++) {
        struct node *l = is_guard(i) && (st->v[i] & F_HELD) ? vars[i]->guard_lock : NULL;
        if (!l || l->nlist != 1 || !same_tokens(l->list[0], e->list[0]))
            continue;
        error_at(&toks[e->first], "'%s' is locked while '%s' holds its lock", expr_text(e->list[0]),
                 vars[i]->name);
        diag_label("waits here for a lock this thread holds");
        note_guard(i);
        diag_help("use '%s', which has the value already, or unlock(%s) first", vars[i]->name,
                  vars[i]->name);
        return;
    }
}

/* wait(cv, g) while another guard holds its lock all the while */
static void wait_check(const struct node *e, const struct sym *g, const struct flowstate *st)
{
    int h = guard_held(st, g, 1 << 30);
    if (h < 0)
        return;
    error_at(&toks[e->first], "wait() while '%s' holds another lock", vars[h]->name);
    diag_label("sleeps here with that lock taken");
    note_guard(h);
    diag_help("unlock(%s) before waiting: no other thread can take that lock while this one sleeps, "
              "and the one that would signal may need it", vars[h]->name);
}

/* the variables declared in tokens first..last (or, label >= 0, those not
 * in scope at the token label) are left at tok: a Thread among them still
 * holding its thread is joined there, then none of them holds anything */
static void leave(struct flowstate *st, int first, int last, int label, int tok)
{
    if (!st->reach)
        return;
    for (int i = 0; i < nvars; i++) {
        struct sym *s = vars[i];
        bool left = label >= 0 ? !(s->tok < label && label <= s->scope_end) : s->tok >= first && s->tok <= last;
        if (left && is_thread(i) && (st->v[i] & F_HELD))
            join_check(s, tok, st, true);
    }
    for (int i = 0; i < nvars; i++) {
        struct sym *s = vars[i];
        bool left = label >= 0 ? !(s->tok < label && label <= s->scope_end) : s->tok >= first && s->tok <= last;
        if (left && !(paths && paths[i]))
            st->v[i] &= (unsigned char)~F_HELD;
    }
}

static unsigned char null_of(struct node *e, struct flowstate *st)
{
    if (!e->type || !e->type->optional)
        return is_null_const(e) ? F_NULL : 0;
    int v = var_of(e);
    if (v >= 0)
        return st->v[v] & F_NULL;
    return F_NULL;
}

static void assigned(struct node *x, struct node *val, struct flowstate *st)
{
    const char *path;
    struct sym *b = x->kind == N_IDENT || x->kind == N_MEMBER ? place_of(x, &path) : NULL;
    unsigned char n = val ? null_of(val, st) : F_NULL;
    if (b)
        places_unknown(b, path, st);        /* what was reached through it */
    /* *p assigned whole: every field reached through p is another value now */
    if (x->kind == N_UNARY && !strcmp(x->op, "*") && (x->a->kind == N_IDENT || x->a->kind == N_MEMBER) &&
        (b = place_of(x->a, &path)))
        places_unknown(b, fmt("%s->", path), st);
    int v = var_of(x);
    if (v >= 0)
        st->v[v] = n;
}

/* a variable or field written or lent as borrow mut: its places may change */
static void may_change(struct node *x, struct flowstate *st)
{
    const char *path;
    struct sym *b = x->kind == N_IDENT || x->kind == N_MEMBER ? place_of(x, &path) : NULL;
    if (b)
        places_unknown(b, path, st);
}

static void expr(struct node *e, struct flowstate *st, int how);
static void cond(struct node *e, struct flowstate *st, struct flowstate *t, struct flowstate *f);
static void stmt(struct node *s, struct flowstate *st);

static void ident(struct node *e, struct flowstate *st, int how)
{
    if (!e->sym)
        return;
    if (e->implicit_move) {
        use(e, st);
        borrow_check(e->sym, U_MOVE, e->first, st);
        moved(e, st, e->first, "returned");
        return;
    }
    use(e, st);
    borrow_check(e->sym, how, e->first, st);
    /* an element written, or the whole lent as borrow mut: it may hold threads now */
    int v = var_of(e);
    if (v >= 0 && (how == U_WRITE || how == U_MUT) && type_is_threads(e->sym->type) && st->reach)
        st->v[v] |= F_HELD;
}

/* a Thread field or element (or an owned slice of them in a field) released
 * or assigned, so joined, at tok: not under a guard, as an element is not
 * followed and a field's NULL only maybe */
static void join_place_check(const struct node *x, int tok, const struct flowstate *st)
{
    int g = guard_held(st, NULL, 1 << 30);
    bool many = type_is_threads(x->type);
    if (g < 0 || !(type_is_thread(x->type) || many))
        return;
    error_at(&toks[tok], "%s joined while '%s' holds a lock",
             many ? fmt("the threads in '%s' are", expr_text(x)) : fmt("'%s' is", expr_text(x)), vars[g]->name);
    diag_label("waits here for %s to end, if it holds %s", many ? "its threads" : "its thread", many ? "any" : "one");
    note_guard(g);
    diag_help("%s may be waiting for that lock: unlock(%s) first, or move %s into a variable and %s it after "
              "the lock is let go", many ? "a thread" : "the thread", vars[g]->name, many ? "the slice" : "the Thread",
              many ? "release" : "join");
}

/* the fields a lent place goes through from its variable, outermost first
 * (as expr_root follows it): r->q[i].name is q, "", name, an index being
 * "" (any element). The count, or -1 when unknown (a call on the way: what
 * it returns may be anything of its argument) or longer than max. */
static int place_path(const struct node *e, const char **path, int max)
{
    int n;
    switch (e->kind) {
    case N_UNARY:
        return place_path(e->a, path, max);
    case N_MEMBER:
    case N_INDEX:
    case N_SUBSLICE:
        n = place_path(e->a, path, max);
        if (n < 0 || n == max)
            return -1;
        path[n] = e->kind == N_MEMBER ? e->name : "";
        return n + 1;
    case N_CALL:
        return -1;
    }
    return 0;
}

/* two places of one variable overlap unless they part at different fields
 * of one struct: &r->cache and r->q[i].name do not, r->q[i] and r->q[j] do */
static bool places_overlap(const struct node *a, const struct node *b)
{
    const char *pa[16], *pb[16];
    int na = place_path(a, pa, 16), nb = place_path(b, pb, 16);
    if (na < 0 || nb < 0)
        return true;
    for (int i = 0; i < na && i < nb; i++)
        if (strcmp(pa[i], pb[i]))
            return false;
    return true;
}

/* a pointer lent as borrow mut (either arm of ?:): who has it may change what it points at */
static void lent_mut(struct node *a, struct flowstate *st)
{
    const char *path;
    struct sym *b;
    if (a->kind == N_IDENT) {
        may_change(a, st);
    } else if (a->kind == N_MEMBER && (b = place_of(a, &path))) {
        places_unknown(b, fmt("%s->", path), st);
    } else if (a->kind == N_UNARY && !strcmp(a->op, "&") && a->a->kind == N_UNARY) {
        lent_mut(a->a->a, st);              /* &*p is p */
    } else if (a->kind == N_COND || a->kind == N_COMMA) {
        if (a->b)
            lent_mut(a->b, st);
        if (a->c)
            lent_mut(a->c, st);
    }
    for (int i = 0; a->kind == N_GENERIC && i < a->nlist; i++)
        lent_mut(a->list[i], st);
}

/* what node n moves, releases or assigns: a local variable or a place, or NULL */
static const struct node *changed_by(const struct node *n)
{
    const struct node *x = n->kind == N_MOVE || n->kind == N_RELEASE || (n->kind == N_ASSIGN && !strcmp(n->op, "=")) ? n->a :
                           n->kind == N_SYNC && (n->name == K_unlock || n->name == K_join) && n->nlist ? n->list[0] : NULL;
    /* (*p = v of a struct that owns: all that is reached through p) */
    bool whole = x && n->kind == N_ASSIGN && x->kind == N_UNARY && x->type && type_owns(x->type) &&
                 (x->a->kind == N_IDENT || is_place(x->a));
    return whole || (x && var_of(x) >= 0) ? x : NULL;
}

/* the token where the tree n names x (a variable, or a place: the place itself), or -1 */
static int names(const struct node *n, const struct node *x)
{
    if (!n || n->kind == N_SIZEOF || n->kind == N_ALIGNOF)
        return -1;
    const char *pn, *px;
    if (n->kind == N_IDENT || (x->kind != N_IDENT && n->kind == N_MEMBER)) {
        const struct sym *s = place_of(n, &pn);
        bool whole = x->kind == N_UNARY;
        if (s && s == place_of(whole ? x->a : x, &px) &&
            (whole ? n->kind == N_MEMBER && !strncmp(pn, fmt("%s->", px), strlen(px) + 2) : !strcmp(pn, px)))
            return n->first;
    }
    const struct node *in[] = { n->a, n->b, n->c, n->d };
    int t = -1;
    for (int i = 0; i < 4 && t < 0; i++)
        t = names(in[i], x);
    for (int i = 0; i < n->nlist && t < 0; i++)
        t = names(n->list[i], x);
    return t;
}

/* The operand x and another of the same call or operator, y before or after
 * it: C computes them in any order, so what x moves, releases or assigns y
 * does not use (a use after a move, in the text, is use()'s to say) */
static void unsequenced(const struct node *x, const struct node *y, bool before, const struct flowstate *st)
{
    if (!x || !y || !st->reach)
        return;
    const struct node *s = changed_by(x);
    int t = s && (before || x->kind == N_ASSIGN) ? names(y, s) : -1;
    if (t >= 0) {
        const char *how = x->kind == N_MOVE ? "moved" : x->kind == N_ASSIGN ? "assigned" :
                          x->kind == N_RELEASE ? "released" : x->name == K_join ? "joined" : "unlocked";
        error_at(&toks[t], "'%s' is used and %s in one expression, in no order", place_text(s), how);
        diag_label("C may compute this after it");
        note_at(&toks[x->first], "%s here", how);
        diag_help("make it two statements: the one that uses '%s' first", place_text(s));
        return;
    }
    const struct node *in[] = { x->a, x->b, x->c, x->d };
    for (int i = 0; i < 4; i++)
        unsequenced(in[i], y, before, st);
    for (int i = 0; i < x->nlist; i++)
        unsequenced(x->list[i], y, before, st);
}

static void unsequenced_list(struct node *const *list, int n, const struct flowstate *st)
{
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++)
            if (i != j)
                unsequenced(list[i], list[j], j < i, st);
}

/* what is lent to one call or put in one { }: each variable, how, and by which expression */
struct lent { struct sym *s; bool mut; struct node *a; struct lent *next; };

static struct lent *lent_add(struct lent *next, struct sym *s, bool mut, struct node *a)
{
    struct lent *l = xalloc(sizeof *l);
    *l = (struct lent){ s, mut, a, next };
    return l;
}

/* prev, and before it what a lends: a borrow, or the borrows of a struct made
 * there ((struct s){ .p = &x }). None is of a value prev has, when either is
 * borrow mut. The parts of a are not compared with each other here: the arms
 * of ?: exclude each other, those of { } are compared where it is walked. */
static struct lent *lends(struct lent *prev, struct node *a, const char *to, const struct flowstate *st)
{
    struct lent *all = prev;
    while (a->kind == N_COMPLIT || (a->kind == N_COMMA && type_borrows(a->type)))
        a = a->kind == N_COMMA ? a->b : a->a;
    struct node *arms[] = { a->b, a->c }, **parts = a->kind == N_INIT ? a->list : arms;
    int nparts = a->kind == N_INIT ? a->nlist : a->kind == N_COND && type_borrows(a->type) ? 2 : 0;
    for (int i = 0; i < nparts; i++)
        for (struct lent *l = lends(prev, parts[i], to, st); l != prev; l = l->next)
            all = lent_add(all, l->s, l->mut, l->a);
    /* only what is lent counts: a value read (l.min) or moved lends nothing;
     * ?: lends what either arm is */
    int nr = 0;
    struct sym **rs = nparts || a->kind == N_MOVE || !a->lent ? NULL : lend_roots(a, &nr);
    for (int k = 0; k < nr; k++) {
        for (struct lent *l = prev; l; l = l->next)
            if (l->s == rs[k] && (a->borrow_mut_use || l->mut) && st->reach && places_overlap(l->a, a)) {
                error_at(&toks[a->first], "'%s' is lent twice to one %s, once as borrow mut", rs[k]->name, to);
                diag_label("lent again here");
                note_at(&toks[l->a->first], "lent here first");
                diag_help("a borrow mut is the only borrow while it lasts: lend it once, or make two %ss", to);
                break;
            }
        all = lent_add(all, rs[k], a->borrow_mut_use, a);
    }
    return all;
}

static void call(struct node *e, struct flowstate *st)
{
    unsequenced_list(e->list, e->nlist, st);
    for (int i = 0; i < e->nlist; i++)
        unsequenced(e->list[i], e->a, true, st);
    if (e->a && e->a->kind == N_IDENT && !e->a->sym && !strcmp(e->a->name, "__builtin_constant_p"))
        return;                         /* it evaluates nothing */
    expr(e->a, st, U_READ);
    struct lent *lent = NULL;
    for (int i = 0; i < e->nlist; i++) {
        struct node *a = e->list[i];
        expr(a, st, a->borrow_mut_use ? U_MUT : U_READ);
        if (a->borrow_mut_use)
            lent_mut(a, st);
        lent = lends(lent, a, "call", st);
    }
}

static void expr(struct node *e, struct flowstate *st, int how)
{
    if (!e)
        return;
    switch (e->kind) {
    case N_IDENT:
        ident(e, st, how);
        return;
    case N_SIZEOF:
    case N_ALIGNOF:
        return;     /* not evaluated */
    case N_MOVE:
    case N_RELEASE: {
        struct node *x = e->a;
        if (x->kind == N_IDENT && x->sym) {
            use(x, st);
            borrow_check(x->sym, U_MOVE, x->first, st);
            int v = var_of(x);
            if (e->kind == N_RELEASE && v >= 0 && is_thread(v) && (st->v[v] & F_HELD))
                join_check(x->sym, e->first, st, false);
            moved(x, st, e->first, e->kind == N_MOVE ? "moved" : "released");
        } else {
            expr(x, st, U_MOVE);
            may_change(x, st);
            if (e->kind == N_RELEASE)
                join_place_check(x, e->first, st);
            moved(x, st, e->first, e->kind == N_MOVE ? "moved" : "released");   /* a field: NULL */
        }
        return;
    }
    case N_ASSIGN: {
        struct node *t = e->a;
        /* (an owned one's value is made before its place is looked at: check.c's PC_SET) */
        if (!t->type || !type_owns(t->type))
            unsequenced(t, e->b, true, st);
        expr(e->b, st, U_READ);
        if (t->kind == N_IDENT && t->sym) {
            if (strcmp(e->op, "="))
                use(t, st);
            borrow_check(t->sym, U_WRITE, t->first, st);
            int v = var_of(t);
            bool thread = v >= 0 && is_thread(v);
            if (thread && (st->v[v] & F_HELD))      /* the thread it held is joined */
                join_check(t->sym, e->first, st, false);
            if (!strcmp(e->op, "="))
                assigned(t, e->b, st);
            if (thread && !is_null_const(e->b))
                st->v[v] |= F_HELD;
        } else {
            /* a place: what borrows its variable ends first (expr's U_WRITE); a
             * Thread there is joined, its old value released */
            expr(t, st, U_WRITE);
            if (!strcmp(e->op, "=")) {
                join_place_check(t, e->first, st);
                assigned(t, e->b, st);      /* a field: its NULL as the value's */
            }
        }
        return;
    }
    case N_PREINC:
    case N_PREDEC:
    case N_POSTINC:
    case N_POSTDEC:
        expr(e->a, st, U_WRITE);
        return;
    case N_UNARY:
        if (!strcmp(e->op, "&")) {
            int v = var_of(e->a);
            if (v >= 0 && e->in_unsafe && type_is_borrow(e->a->type))
                st->v[v] &= (unsigned char)~F_UNSET;    /* given its value there, maybe */
            expr(e->a, st, how == U_MUT || e->borrow_mut_use ? U_MUT : U_READ);
            may_change(e->a, st);       /* through the address its fields may change */
            return;
        }
        /* *p written, moved out of or lent as borrow mut: what p borrows from too */
        expr(e->a, st, !strcmp(e->op, "*") ? how : U_READ);
        return;
    case N_MEMBER:
        expr(e->a, st, how);
        /* a place followed for NULL; writing or lending what it points
         * at leaves it as it is (assignment: assigned; &place: N_UNARY) */
        if (var_of(e) >= 0)
            use(e, st);
        return;
    case N_INDEX:
        unsequenced_list((struct node *[]){ e->a, e->b }, 2, st);
        expr(e->a, st, how);
        expr(e->b, st, U_READ);
        return;
    case N_SUBSLICE:
        unsequenced_list((struct node *[]){ e->a, e->b, e->c }, 3, st);
        expr(e->a, st, how == U_MUT || (e->type && e->type->own == OWN_BORROW_MUT && e->borrow_mut_use)
                       ? U_MUT : U_READ);
        expr(e->b, st, U_READ);
        expr(e->c, st, U_READ);
        return;
    case N_CALL:
    case N_COPY:            /* its two slices are lent as a call's arguments */
    case N_SEARCH:          /* compare(), find(): the same, read */
        call(e, st);
        return;
    case N_SYNC: {
        struct node *a = e->nlist ? e->list[0] : NULL;
        if (a && (e->name == K_unlock || e->name == K_join) && a->kind == N_IDENT && a->sym) {
            use(a, st);
            borrow_check(a->sym, U_MOVE, a->first, st);
            if (e->name == K_join)
                join_check(a->sym, e->first, st, false);
            moved(a, st, e->first, e->name == K_join ? "joined" : "unlocked");
            return;
        }
        if (e->name == K_wait && e->nlist == 2) {
            /* g's lock let go and taken again: nothing borrowed of it lasts */
            struct node *g = e->list[1];
            expr(a, st, U_READ);
            expr(g, st, U_MUT);
            if (g->kind == N_IDENT && g->sym) {
                wait_check(e, g->sym, st);
                may_change(g, st);          /* another thread had the lock meanwhile */
            }
            return;
        }
        for (int i = 0; i < e->nlist; i++)
            expr(e->list[i], st, U_READ);
        if (e->name == K_lock && e->nlist == 1)
            relock_check(e, st);
        return;
    }
    case N_BINARY:
        if (!strcmp(e->op, "&&") || !strcmp(e->op, "||")) {
            struct flowstate *t = st_new(false), *f = st_new(false);
            cond(e, st, t, f);
            st_set(st, t);
            st_join(st, f);
            return;
        }
        unsequenced_list((struct node *[]){ e->a, e->b }, 2, st);
        expr(e->a, st, U_READ);
        expr(e->b, st, U_READ);
        return;
    case N_COND: {
        struct flowstate *t = st_new(false), *f = st_new(false);
        cond(e->a, st, t, f);
        /* an arm is used as the whole is (lent as borrow mut, written through) */
        if (e->b)
            expr(e->b, t, how);
        expr(e->c, f, how);
        st_set(st, t);
        st_join(st, f);
        return;
    }
    case N_STMTEXPR:
        stmt(e->a, st);
        return;
    case N_GENERIC: {
        /* one of its values is evaluated, which is not worked out; what chooses it never is */
        struct flowstate *in = st_dup(st);
        for (int i = 0; i < e->nlist; i++) {
            struct flowstate *one = st_dup(in);
            expr(e->list[i], one, how);
            if (i)
                st_join(st, one);
            else
                st_set(st, one);
        }
        return;
    }
    case N_ATOMIC:
        unsequenced_list(e->list, e->nlist, st);
        for (int i = 0; i < e->nlist; i++)
            expr(e->list[i], st, U_READ);
        return;
    case N_INIT: {
        struct lent *lent = NULL;
        for (int i = 0; i < e->nlist; i++) {
            expr(e->list[i], st, e->list[i]->borrow_mut_use ? U_MUT : U_READ);
            if (e->list[i]->borrow_mut_use)
                lent_mut(e->list[i], st);
            lent = lends(lent, e->list[i], "struct", st);
        }
        return;
    }
    case N_LEN:
        expr(e->a, st, U_READ);
        return;
    default:
        expr(e->a, st, U_READ);
        expr(e->b, st, U_READ);
        expr(e->c, st, U_READ);
        for (int i = 0; i < e->nlist; i++)
            expr(e->list[i], st, U_READ);
        return;
    }
}

/* the states where e is true and where it is false */
static void cond(struct node *e, struct flowstate *st, struct flowstate *t, struct flowstate *f)
{
    if (e->kind == N_UNARY && !strcmp(e->op, "!")) {
        cond(e->a, st, f, t);
        return;
    }
    if (e->kind == N_BINARY && (!strcmp(e->op, "&&") || !strcmp(e->op, "||"))) {
        bool and = e->op[0] == '&';
        struct flowstate *at = st_new(false), *af = st_new(false);
        cond(e->a, st, at, af);
        struct flowstate *bt = st_new(false), *bf = st_new(false);
        cond(e->b, and ? at : af, bt, bf);
        if (and) {
            st_set(t, bt);
            st_set(f, af);
            st_join(f, bf);
        } else {
            st_set(t, at);
            st_join(t, bt);
            st_set(f, bf);
        }
        return;
    }
    int v = -1;
    bool nonnull_if_true = true;
    if (e->kind == N_BINARY && (!strcmp(e->op, "==") || !strcmp(e->op, "!="))) {
        struct node *x = is_null_const(e->b) ? e->a : is_null_const(e->a) ? e->b : NULL;
        if (x)
            v = var_of(x);
        nonnull_if_true = e->op[0] == '!';
    } else {
        v = var_of(e);
    }
    expr(e, st, U_READ);
    st_set(t, st);
    st_set(f, st);
    if (v >= 0) {
        struct flowstate *nn = nonnull_if_true ? t : f, *null = nonnull_if_true ? f : t;
        nn->v[v] &= (unsigned char)~F_NULL;
        null->v[v] &= (unsigned char)~F_HELD;       /* a NULL Thread holds none */
    }
}

/* --- statements -------------------------------------------------------------------------- */
struct ctx { struct node *n; struct flowstate *brk, *cont, *head; bool has_default; struct ctx *up; };
static struct ctx *ctxs;        /* the innermost loop or switch */

static struct ctx *ctx_of(struct node *target)
{
    struct ctx *x = ctxs;
    while (x && x->n != target)
        x = x->up;
    return x;
}

static struct ctx *ctx_push(struct node *n)
{
    struct ctx *x = xalloc(sizeof *x);
    x->n = n;
    x->brk = st_new(false);
    x->cont = n->kind == N_SWITCH ? NULL : st_new(false);
    x->up = ctxs;
    return ctxs = x;
}

static void decl(struct node *d, struct flowstate *st)
{
    expr(d->a, st, U_READ);             /* its arrays' lengths */
    for (int i = 0; i < d->nlist; i++) {
        struct node *v = d->list[i];
        if (v->a)
            expr(v->a, st, v->a->borrow_mut_use ? U_MUT : U_READ);
        if (v->a && v->a->borrow_mut_use)
            lent_mut(v->a, st);
        if (v->sym && v->sym->id >= 0 && v->sym->id < nvars && vars[v->sym->id] == v->sym) {
            int id = v->sym->id;
            if (!v->a && (v->type->kind == TY_STRUCT || v->type->kind == TY_UNION || v->type->kind == TY_MUTEX ||
                          v->type->kind == TY_ARRAY))
                st->v[id] = 0;          /* owned fields or elements, or a lock: zeroed (check.c) */
            else if (!v->a)
                st->v[id] = F_UNSET | (v->type->optional ? F_NULL : 0);
            else
                st->v[id] = null_of(v->a, st);
            /* a guard holds its lock, a Thread its thread */
            if (v->a && !is_null_const(v->a) &&
                (v->type->guard || type_is_thread(v->type) || type_is_threads(v->type)))
                st->v[id] |= F_HELD;
        }
        if (v->sym)
            places_unknown(v->sym, "", st);
        if (v->a && type_borrows(v->type) && v->sym) {
            /* a borrowing struct (4.3) borrows what each of its borrows was
             * made of, until its scope ends: from { } its fields' values, from
             * a call or another struct what expr_root says */
            int n;
            const struct node **lent = init_lent(v->a, &n);
            if (v->a->kind != N_INIT && v->a->kind != N_COMPLIT) {
                lent[0] = v->a;
                n = 1;
            }
            for (int k = 0; k < n; k++) {
                int nr;
                struct sym **rs = expr_roots(lent[k], &nr);     /* ?: borrows what either arm is */
                for (int j = 0; j < nr; j++)
                    borrow_add(rs[j], v->sym, lent[k] == v->a ? type_borrows_mut(v->type) : lent[k]->borrow_mut_use, v->first);
            }
        }
        if (v->a && type_is_borrow(v->type)) {
            int nr;
            struct sym **rs = expr_roots(v->a, &nr);
            /* a guard only reads what its Mutex is in: other locks of it may be taken */
            for (int j = 0; j < nr; j++)
                borrow_add(rs[j], v->sym, v->type->own == OWN_BORROW_MUT && !v->type->guard, v->first);
        }
    }
}

static void loop_end(struct node *n, struct flowstate *backedge)
{
    if (st_join(back_of(n), backedge))
        changed = true;
}

static void stmt(struct node *s, struct flowstate *st)
{
    if (!s)
        return;
    switch (s->kind) {
    case N_BLOCK: {
        int nb = nborrows;
        for (int i = 0; i < s->nlist; i++)
            stmt(s->list[i], st);
        leave(st, s->first, s->last, -1, s->last);
        nborrows = nb;
        return;
    }
    case N_UNSAFE:
        stmt(s->a, st);
        return;
    case N_DECL:
        decl(s, st);
        return;
    case N_EXPR:
        expr(s->a, st, U_READ);
        return;
    case N_IF: {
        struct flowstate *t = st_new(false), *f = st_new(false);
        cond(s->a, st, t, f);
        stmt(s->b, t);
        if (s->c)
            stmt(s->c, f);
        st_set(st, t);
        st_join(st, f);
        return;
    }
    case N_WHILE:
    case N_FOR: {
        int nb = nborrows;
        struct node *body = s->kind == N_WHILE ? s->b : s->d;
        struct node *c = s->kind == N_WHILE ? s->a : s->b;
        if (s->kind == N_FOR) {
            if (s->a && s->a->kind == N_DECL)
                decl(s->a, st);
            else
                expr(s->a, st, U_READ);
        }
        st_join(st, back_of(s));
        struct flowstate *t = st_new(false), *f = st_new(false);
        if (c)
            cond(c, st, t, f);
        else
            st_set(t, st);
        struct ctx *x = ctx_push(s);
        stmt(body, t);
        st_join(t, x->cont);
        if (s->kind == N_FOR)
            expr(s->c, t, U_READ);
        loop_end(s, t);
        st_set(st, f);
        st_join(st, x->brk);
        if (s->kind == N_FOR)
            leave(st, s->first, s->last, -1, s->last);     /* the variables its first clause declares */
        ctxs = x->up;
        nborrows = nb;
        return;
    }
    case N_DO: {
        st_join(st, back_of(s));
        struct ctx *x = ctx_push(s);
        stmt(s->b, st);
        st_join(st, x->cont);
        struct flowstate *t = st_new(false), *f = st_new(false);
        cond(s->a, st, t, f);
        loop_end(s, t);
        st_set(st, f);
        st_join(st, x->brk);
        ctxs = x->up;
        return;
    }
    case N_SWITCH: {
        expr(s->a, st, U_READ);
        struct ctx *x = ctx_push(s);
        x->head = st_dup(st);
        struct flowstate *in = st_new(false);
        stmt(s->b, in);
        st_set(st, in);
        st_join(st, x->brk);
        if (!x->has_default)
            st_join(st, x->head);
        ctxs = x->up;
        return;
    }
    case N_CASE:
    case N_DEFAULT: {
        struct ctx *x = s->target ? ctx_of(s->target) : NULL;
        if (x && x->head) {
            st_join(st, x->head);
            if (s->kind == N_DEFAULT)
                x->has_default = true;
        }
        stmt(s->b, st);
        return;
    }
    case N_LABEL:
        st_join(st, back_of(s));
        stmt(s->a, st);
        return;
    case N_GOTO:
        if (s->a)
            expr(s->a, st, U_READ);
        else if (s->target) {
            leave(st, 0, 0, s->target->first, s->first);
            if (st_join(back_of(s->target), st))
                changed = true;
        }
        st->reach = false;
        return;
    case N_BREAK:
    case N_CONTINUE: {
        struct ctx *x = s->target ? ctx_of(s->target) : NULL;
        if (x) {
            /* what the jump leaves: the loop or switch, or the loop's body */
            struct node *n = s->target, *body = n->kind == N_FOR ? n->d : n->b;
            if (s->kind == N_BREAK) {
                leave(st, n->first, n->last, -1, s->first);
                st_join(x->brk, st);
            } else if (x->cont) {
                leave(st, body->first, body->last, -1, s->first);
                st_join(x->cont, st);
            }
        }
        st->reach = false;
        return;
    }
    case N_RETURN:
        expr(s->a, st, U_READ);
        leave(st, cur_fn->first, cur_fn->last, -1, s->first);
        st->reach = false;
        return;
    default:
        return;
    }
}

/* the variables to follow: owned and optional locals and parameters */
static void track(struct sym *s, const char *path)
{
    vars = realloc(vars, (size_t)(nvars + 1) * sizeof *vars);
    paths = realloc(paths, (size_t)(nvars + 1) * sizeof *paths);
    if (!vars || !paths)
        fatal("out of memory");
    if (!path)
        s->id = nvars;
    vars[nvars] = s;
    paths[nvars++] = path;
}

static bool followed(const struct type *t)
{
    /* a struct holding a Mutex, a Condvar or an atomic is moved, not copied */
    return t && (t->optional || type_owns(t) || t->guard ||
                 ((t->kind == TY_STRUCT || t->kind == TY_UNION) && type_sync_held(t)));
}

static void collect(struct node *n)
{
    if (!n)
        return;
    if (n->kind == N_DECL)
        for (int i = 0; i < n->nlist; i++) {
            struct node *v = n->list[i];
            /* (a borrow declared without a value is NULL until unsafe { } gives it one) */
            bool later = !v->a && !n->in_unsafe && type_is_borrow(v->type) && v->type->kind == TY_PTR;
            if (v->sym && v->sym->kind == S_VAR && !v->sym->is_static && (followed(v->type) || later))
                track(v->sym, NULL);
        }
    /* an Option field of a local variable, each way to it once */
    if (n->kind == N_MEMBER && n->type && n->type->optional) {
        const char *path;
        struct sym *b = place_of(n, &path);
        if (b && b->kind == S_VAR && !b->global && !b->is_static && find_place(b, path) < 0)
            track(b, path);
    }
    collect(n->a);
    collect(n->b);
    collect(n->c);
    collect(n->d);
    for (int i = 0; i < n->nlist; i++)
        collect(n->list[i]);
}

/* a pointer or a slice in a value of t */
static bool holds_pointer(const struct type *t)
{
    while (t->kind == TY_ARRAY)
        t = t->base;
    for (int i = 0; (t->kind == TY_STRUCT || t->kind == TY_UNION) && t->tag && i < t->tag->nfields; i++)
        if (holds_pointer(t->tag->fields[i].type))
            return true;
    return t->kind == TY_PTR || t->kind == TY_SLICE;
}

void flow_function(struct node *fn)
{
    cur_fn = fn;
    nvars = 0;
    for (int i = 0; i < fn->nparams; i++) {
        struct sym *p = fn->params[i]->sym;
        if (followed(p->type))
            track(p, NULL);
    }
    collect(fn->body);
    note_function(fn);
    moved_at = realloc(moved_at, (size_t)(nvars + 1) * sizeof *moved_at);
    moved_how = realloc(moved_how, (size_t)(nvars + 1) * sizeof *moved_how);
    /* kept from pass to pass: a move later in a loop is named at a use before it */
    for (int i = 0; i < nvars; i++) {
        moved_at[i] = -1;
        moved_how[i] = NULL;
    }
    /* (it ends: each pass but the last adds a bit to what some label or loop keeps) */
    for (bool last = false, first = true; !last; first = false) {
        last = !changed && !first;
        pc_quiet = !last;
        changed = false;
        nborrows = 0;
        ctxs = NULL;
        struct flowstate *st = st_new(true);
        for (int i = 0; i < nvars; i++) {
            st->v[i] = paths[i] || (vars[i]->is_param && vars[i]->type->optional) ? F_NULL : 0;
            if (vars[i]->is_param && is_thread(i))
                st->v[i] |= F_HELD;
        }
        stmt(fn->body, st);
        leave(st, fn->first, fn->body->first - 1, -1, fn->body->last);     /* the parameters */
        /* the end reached without a return: the pointer the caller would get
         * is what a register held */
        if (last && st->reach && fn->type->base && holds_pointer(fn->type->base))
            edit_pre(fn->body->last, fmt("pc_stop(%s, \"the end of a function that returns a value\"); ",
                                         where(fn->body->last)));
        /* its callers' code goes on into whatever comes after the call */
        if (last && st->reach && fn->sym->noreturn)
            edit_pre(fn->body->last, fmt("pc_stop(%s, \"the end of a function that does not return\"); ",
                                         where(fn->body->last)));
    }
    pc_quiet = false;
}
