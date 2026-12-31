/* PECC's Personal C front (PERSONALC.md): a .pc's
 * preprocessed text in, plain C23 out, in memory (pecc_pc_front in
 * peccpc.c: pecc compiles that C, or --to-c writes it); a .ph as written
 * to a .h. C23 with stdio, stdlib and string only, so pecc builds it and it
 * runs inside the OS.
 *
 * The passes:
 *   lex.c    preprocessed text to tokens; `# N "file"` markers say which
 *            file each token came from, so the new keywords are keywords
 *            only on lines from .pc and .ph files (PERSONALC.md 3)
 *   parse.c  declarations, statements and expressions to a tree, with C's
 *            types and scopes; plain C (headers) is only declared, its
 *            function bodies skipped
 *   check.c  the types of expressions and the rules that need no control
 *            flow (unsafe, safe calls, slices, conversions), and the edits
 *            that lower Personal C to C
 *   flow.c   the rules that need control flow: use after move, NULL
 *            before use, borrows
 *   emit.c   the tokens again with the edits applied, the prelude and the
 *            slice helpers
 *   diag.c   the messages, with the source lines they are about
 * and in peccpc.c: the passes in order on one unit (pecc_pc_front), the
 * memory and string helpers.
 *
 * The output is the input's tokens with edits (text before, in place of or
 * after a token, or in place of a range), not a printed tree, so plain C
 * passes through token for token. */
#ifndef PC_H
#define PC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

/* --- memory and strings ---------------------------------------------------- */
void *xalloc(size_t n);                 /* zeroed, never freed */
char *xstrndup(const char *s, size_t n);
const char *intern(const char *s, size_t n);
const char *fmt(const char *f, ...) __attribute__((format(printf, 1, 2)));  /* a new string */

/* --- diagnostics (diag.c) ----------------------------------------------------- */
/* Rust's layout: the title, the place (file:line:col), the source line
 * with the token underlined and a label beside it, other places, then
 * "= help:" and "= note:" lines. error_at starts a message; the calls after
 * it add to that message until the next error_at (or diag_flush):
 *   diag_label   the words beside the underline: what is wrong right there
 *   diag_span    the underline goes on to this token (on the same line)
 *   note_at      another place, underlined with '-', with its words
 *   diag_help    "= help:" what would fix it
 *   diag_note    "= note:" what else is worth knowing */
struct tok;
struct node;
extern int pc_errors;
extern bool pc_quiet;                   /* flow.c's trial runs report nothing */
#define PC_PRINTF(a, b) __attribute__((format(printf, a, b)))
void error_at(const struct tok *t, const char *f, ...) PC_PRINTF(2, 3);
void error_node(const struct node *e, const char *f, ...) PC_PRINTF(2, 3);  /* the whole expression underlined */
void diag_span(const struct tok *last);
void diag_label(const char *f, ...) PC_PRINTF(1, 2);
void diag_help(const char *f, ...) PC_PRINTF(1, 2);
void diag_note(const char *f, ...) PC_PRINTF(1, 2);
void note_at(const struct tok *t, const char *f, ...) PC_PRINTF(2, 3);
void diag_flush(void);
_Noreturn void diag_fatal(void);        /* the message started is the last: written, exit 1 */
_Noreturn void fatal(const char *f, ...) PC_PRINTF(1, 2);
void warning(const char *f, ...) PC_PRINTF(1, 2);   /* "pecc: warning: ..." at once */

/* --- other programs (peccpc.c) ---------------------------------------------- */
/* runs argv (argv[0] looked up as a program), its output ours: its exit
 * status; -1 when there is no such program, -2 when it could not be
 * started or did not finish (*why says why) */
int run_program(char *const *argv, const char **why);

/* --- tokens (lex.c) --------------------------------------------------------- */
enum { T_EOF, T_IDENT, T_NUM, T_CHAR, T_STR, T_PUNCT };

struct piece;
/* tokens from one up to `to` replaced by p; several nodes starting at one
 * token each have their own (newest first: an outer node's is made after
 * its kids'), and a copy of a range writes the newest of its own */
struct skip {
    int to;
    struct piece *p;
    bool expanding;             /* emit.c: being written (a copy of its own range inside it is the tokens) */
    struct skip *next;
};
struct edit {
    struct piece *pre, *post;   /* text before and after the token */
    struct piece *repl;         /* the token's own text replaced */
    bool has_repl;
    struct skip *skips;
    struct type *span;          /* parse.c: Slice<T> or Option<T> up to span_to, not lowered yet */
    int span_to;
};

struct tok {
    int kind;
    const char *text;           /* interned */
    const char *file;           /* interned */
    int line, col;
    bool pc;                    /* from a .pc or .ph line */
    bool space;                 /* white space before it */
    const char *directives;     /* #pragma (or a .ph's #-lines) before it, verbatim */
    struct edit *edit;
};

extern struct tok *toks;
extern int ntoks;
void lex(const char *text, const char *file, bool header_mode);
bool is_pc_file(const char *name);

/* the keywords (interned, compared by pointer) */
extern const char *K_owned, *K_borrow, *K_mut, *K_move, *K_Slice, *K_len,
    *K_subslice, *K_Option, *K_unsafe, *K_safe, *K_alloc, *K_alloc_slice,
    *K_release, *K_from_raw, *K_copy, *K_shared, *K_weak, *K_Mutex, *K_Atomic, *K_LockGuard,
    *K_load, *K_store, *K_swap, *K_compare_swap, *K_fetch_add, *K_fetch_sub, *K_fetch_and,
    *K_fetch_or, *K_fetch_xor, *K_Condvar, *K_Thread, *K_lock, *K_unlock, *K_wait, *K_signal,
    *K_broadcast, *K_spawn, *K_join, *K_share, *K_compare, *K_find, *K_saturate;
bool is_kw(const struct tok *t, const char *kw);   /* a Personal C keyword */
bool is_p(const struct tok *t, const char *punct);  /* a punctuator or C keyword */

/* --- types ------------------------------------------------------------------ */
enum {
    TY_UNKNOWN, TY_VOID, TY_BOOL, TY_INT, TY_FLOAT, TY_PTR, TY_ARRAY,
    TY_FUNC, TY_STRUCT, TY_UNION, TY_ENUM, TY_SLICE, TY_NULLPTR,
    TY_MUTEX,                   /* Mutex<base>: pc_mutex_T, its value reached only through lock() */
    TY_COND,                    /* Condvar: pc_cond */
    TY_THREAD                   /* Thread, behind an owned pointer: pc_thread */
};
enum { OWN_NONE, OWN_OWNED, OWN_BORROW, OWN_BORROW_MUT, OWN_SHARED };

struct type;
struct field { const char *name; struct type *type; bool in_union; };   /* (an anonymous union's, in a struct) */
struct tagdef {
    const char *name;           /* NULL: anonymous */
    int kind;                   /* TY_STRUCT, TY_UNION, TY_ENUM */
    struct field *fields;
    int nfields;
    bool complete;
    bool flat;                  /* an anonymous member's fields are among its own: not C's positions */
    int drops;                  /* type_drops: 0 not known yet, 1 working it out, 2 no, 3 yes */
    int thread[2];              /* type_sendable, type_shareable: 0 not known yet, 1 no, 2 yes,
                                 * 3 + depth working it out */
    int thread_bad[2];          /* when no: the field that is not */
};
struct param {
    const char *name;
    struct type *type;
    int first, last;            /* its tokens */
    int name_tok;               /* -1: no name */
};

struct type {
    int kind;
    struct type *base;          /* PTR, ARRAY, SLICE: what to; FUNC: the return type */
    bool is_const, is_volatile, is_unsigned;
    int own;                    /* PTR and SLICE in Personal C: OWN_* */
    bool optional;              /* may be NULL (PTR, SLICE) */
    bool atomic;                /* INT, BOOL, ENUM: Atomic<T>, used only through the built-ins */
    bool guard;                 /* PTR (borrow mut): LockGuard<base>, kept in a local variable */
    const char *spelling;       /* INT, FLOAT, VOID, BOOL: as C spells it; MUTEX, COND, THREAD: C's name */
    bool integer;               /* UNKNOWN, spelled typeof, auto or _Atomic(T): an integer, though which is not worked out */
    const char *tdname;         /* reached through this typedef name */
    struct tagdef *tag;         /* STRUCT, UNION, ENUM */
    long arrlen;                /* ARRAY: -1 unknown */
    long fixed;                 /* PTR: an array parameter of this length (borrow T a[N]; C's T a[N] too) */
    struct param *params;       /* FUNC */
    int nparams;
    bool variadic, oldstyle;
    bool safe;                  /* FUNC: callable from safe code (declared in Personal C or `safe`) */
    int format;                 /* FUNC: printf-style, its format the parameter of this number (1: the first; format attribute) */
};

struct type *type_new(int kind);
struct type *type_copy(const struct type *t);
struct type *type_ptr(struct type *base);
bool type_is_ptr(const struct type *t);
bool type_is_func_ptr(const struct type *t);
struct type *type_func_of(struct type *t);  /* FUNC or pointer to FUNC, else NULL */
bool type_has_vla(const struct type *t);     /* an array of variable length, at any depth */
/* what a borrowed parameter reaches may be marked restrict in C (6) */
bool type_restrictable(const struct type *t);
bool type_same(const struct type *a, const struct type *b);
struct type *type_unqual(const struct type *t);
struct field *type_field(const struct type *t, const char *name);
/* the C spelling of a declaration of name (NULL: abstract) with t lowered */
const char *type_c(const struct type *t, const char *name);
/* a slice's element type in C (const for a borrow) and its helpers' name */
const char *slice_elem_c(const struct type *t);
const char *slice_name(const struct type *t);
const char *type_pc(const struct type *t);  /* as Personal C writes it, for messages */
/* A struct with owned fields (PERSONALC.md 4.2) has a drop function that
 * releases them: its values are moved, never copied, and released at the
 * end of their scope. type_owns: a value that is moved and released (an
 * owned pointer or slice, or such a struct). */
bool type_drops(const struct type *t);
bool type_owns(const struct type *t);
bool type_owners(const struct type *t);
bool type_is_borrow(const struct type *t);
/* a borrowing struct: a borrow among its fields (4.3); _mut: a borrow mut */
bool type_borrows(const struct type *t);
bool type_borrows_mut(const struct type *t);
/* the same type and the same words (owned, borrow, shared, Option), at every
 * level; of two functions; of what two pointers or slices reach (ro: only read) */
bool type_match(const struct type *a, const struct type *b);
bool type_func_match(const struct type *to, const struct type *from);
bool type_words(const struct type *to, const struct type *from, bool ro);
const char *drop_name(const struct type *st);      /* pc_drop_struct_node */
const char *release_name(const struct type *t);    /* what releases a value of t, given its address */
void drop_use(const struct type *st, int tok);     /* emit.c: its drop function is needed */
/* Sendable (may be moved to another thread) and Shareable (may be reached
 * by several threads at once), PERSONALC.md 5.1, as Rust's Send and Sync;
 * remembered per struct (tagdef.thread). When t is not, *why (if given)
 * says which part of it is not and what that part is. */
struct thread_why {
    const char *path;           /* the part, from the value: "" itself, "p", "in.p", "next->p",
                                 * "data[i].p", "*p" (what an owned pointer to a non-struct points at) */
    const char *what;           /* what that part is: "a raw pointer", "a borrow", ... */
    const struct type *type;    /* that part's type */
};
bool type_sendable(const struct type *t, struct thread_why *why);
bool type_shareable(const struct type *t, struct thread_why *why);
/* why, as a message says it: "field 'p' is a raw pointer", "it is a borrow" */
const char *thread_why_text(const struct thread_why *why);
/* an Atomic<T> in it by value (itself, an element, a field): such a value is
 * never const (a const object may be in read-only memory) */
bool type_holds_atomic(const struct type *t);
/* what synchronizes in it by value, as a message names it ("an atomic", "a
 * Mutex", "a Condvar"), or NULL: changed through a read-only borrow, so
 * never const, and never copied as bytes (PERSONALC.md 5.3, 5.4) */
const char *type_sync_held(const struct type *t);
/* Mutex<T>'s C name, pc_mutex_T (T as C writes it) */
const char *mutex_name(const struct type *value);
bool type_is_thread(const struct type *t);         /* owned Thread *, Option or not */
bool type_is_threads(const struct type *t);        /* an owned slice or an array of them */

/* --- symbols ---------------------------------------------------------------- */
enum { S_VAR, S_FUNC, S_TYPEDEF, S_ENUMC };
struct node;
struct sym {
    int kind;
    const char *name;
    struct type *type;
    bool pc;                    /* declared in Personal C */
    bool global, is_static, is_param, defined, is_constexpr;
    bool noreturn;              /* a function some declaration says does not return */
    int tok;                    /* where it was declared */
    int scope_end;              /* last token of its scope (locals) */
    int id;                     /* flow.c's index (locals of one function), -1 */
    bool addr_taken;
    bool addr_escapes;          /* &v or &v.f... other than as a call's borrow argument (check.c) */
    struct sym *borrows_from;   /* a borrow variable: what its value borrows (check.c) */
    struct node *guard_lock;    /* a LockGuard variable: the lock() that made it (check.c) */
};

/* --- the tree ---------------------------------------------------------------- */
enum {
    /* expressions */
    N_IDENT, N_NUM, N_STR, N_CHAR, N_CALL, N_INDEX, N_MEMBER, N_POSTINC,
    N_POSTDEC, N_PREINC, N_PREDEC, N_UNARY, N_CAST, N_SIZEOF, N_ALIGNOF,
    N_BINARY, N_ASSIGN, N_COND, N_COMMA, N_COMPLIT, N_STMTEXPR, N_INIT,
    N_GENERIC, N_BUILTIN, N_LABELADDR,
    N_MOVE, N_LEN, N_SUBSLICE, N_ALLOC, N_ALLOC_SLICE, N_RELEASE, N_FROM_RAW, N_COPY,
    N_SEARCH,                   /* compare(a, b), find(s, v): name the built-in, list its arguments */
    N_SATURATE,                 /* saturate(type, a) */
    N_ATOMIC,                   /* load, store, swap, ...: name the built-in, list its arguments */
    N_SYNC,                     /* lock, unlock, wait, signal, broadcast, join: the same */
    N_SPAWN,                    /* spawn(a, b): a the function, b its argument or NULL */
    N_SHARE,                    /* share(a): a shared pointer made of an owned one, or one more owner */
    /* statements */
    N_BLOCK, N_UNSAFE, N_IF, N_WHILE, N_DO, N_FOR, N_SWITCH, N_CASE,
    N_DEFAULT, N_LABEL, N_GOTO, N_BREAK, N_CONTINUE, N_RETURN, N_EXPR,
    N_EMPTY, N_ASM, N_DECL, N_STATICASSERT,
    /* declarations */
    N_VAR, N_FUNC
};

struct flowstate;
struct node {
    int kind;
    int first, last;            /* its tokens */
    int pf, pl;                 /* with the parentheses around it, if any: edits around its value */
    bool pc;                    /* Personal C (checked) */
    bool in_unsafe;
    struct type *type;          /* expressions: check.c's; N_CAST, N_SIZEOF, ...: the type named */
    struct node *a, *b, *c, *d; /* N_DECL: a its arrays' lengths that are not constant, joined by commas */
    struct node **list;
    int nlist;
    struct sym *sym;            /* N_IDENT, N_VAR, N_FUNC, N_LABEL, N_GOTO */
    const char *op;             /* N_UNARY, N_BINARY, N_ASSIGN, N_MEMBER ("." or "->") */
    const char *name;           /* N_MEMBER, N_LABEL, N_GOTO */
    int tnfirst, tnlast;        /* N_ALLOC, N_ALLOC_SLICE, N_CAST, ...: the type name's tokens */
    bool is_typename;           /* N_SIZEOF, N_ALIGNOF: of a type */
    int desig, ndesig;          /* an element of N_INIT: its designators' first token (.f, [i]), how many */
    /* check.c's findings for flow.c */
    bool need_nonnull;          /* this use needs a non-NULL value */
    bool implicit_move;         /* `return x` of an owned local */
    bool borrow_mut_use;        /* passed as or made a `borrow mut` */
    bool lent;                  /* given where a borrow is wanted (flow.c: lent twice to one call) */
    bool write_use;
    bool atomic_ok;             /* an Atomic used as the built-in or the operator above wants (check.c) */
    struct node *target;        /* N_GOTO: its label; N_BREAK, N_CONTINUE: the loop */
    /* flow.c: loop heads and labels, what reaches them from below */
    struct flowstate *back;
    /* N_FUNC */
    struct type *func;          /* a definition's in Personal C, with its parameters */
    struct node *body;
    struct node **params;       /* N_VAR of each named parameter */
    int nparams;
    struct node **labels;       /* N_LABEL in the body */
    int nlabels;
    struct node **gotos;
    int ngotos;
};

struct node *node_new(int kind, int first);
void node_add(struct node *n, struct node *kid);

/* the translation unit, in order: N_DECL and N_FUNC (Personal C's and C's) */
extern struct node **unit;
extern int nunit;
extern bool header_mode;        /* a .ph to a .h, no preprocessing */
void parse_unit(void);
/* an integer constant expression's value (numbers, + - * / <<), or -1 */
long const_value(const struct node *e);
bool const_expr(const struct node *e);          /* whether e is one (check.c) */

/* --- the passes ---------------------------------------------------------------- */
void check_unit(void);
void flow_function(struct node *fn);
bool is_null_const(const struct node *e);
struct sym *expr_root(const struct node *e);
struct sym **expr_roots(const struct node *e, int *n);     /* expr_root's, both arms of ?: */
struct sym **lend_roots(const struct node *e, int *n);     /* and globals and static locals */
/* the values an initializer of a borrowing struct lends to its borrow fields (check.c) */
const struct node **init_lent(const struct node *e, int *n);
/* a field of a local variable through `.` and owned or borrowed `->` (check.c) */
bool is_place(const struct node *e);
const char *place_text(const struct node *e);
const char *expr_text(const struct node *e);      /* as written, for messages */

/* edits (emit.c) */
struct piece {
    struct piece *next;
    const char *text;           /* NULL: the tokens first..last, edits applied */
    int first, last;
    int of, ol;                 /* the node it lowers: a copy of a range takes only its own */
};
/* the node the edits made now belong to (check.c sets it) */
extern int edit_of, edit_ol;
struct edit *tok_edit(int t);
void edit_pre(int t, const char *text);       /* prepended: call after the node's kids, so outer is first */
void edit_post(int t, const char *text);      /* appended: call after the node's kids, so inner is first */
void edit_post_range(int t, int first, int last);
void edit_pre_pieces(int t, struct piece *p);   /* prepended, as edit_pre */
void edit_post_pieces(int t, struct piece *p);  /* appended, as edit_post */
void pieces_blank(struct piece *p, int n);      /* the first n pieces of p made empty: an edit taken back */
void edit_replace(int t, const char *text);
void edit_skip(int first, int last, const char *text);
void edit_skip_pieces(int first, int last, struct piece *p);
struct piece *piece_text(const char *text);
struct piece *piece_range(int first, int last);
struct piece *pieces(struct piece *a, ...);   /* joined, NULL-terminated */
const char *where(int t);                      /* a check's place as C arguments: pc_fN, line << 12 | column */

/* slice types used, for their typedefs and helpers */
void slice_use(const struct type *t, int decl_tok);
/* Mutex<T> types used (their typedefs and lock helpers), thread functions
 * started (a wrapper each), and whether the threads' prelude is needed */
void mutex_use(const struct type *m, int decl_tok);
void spawn_use(const char *fn, bool arg, int tok);
void sync_use(void);
/* the C, malloc'd and NUL-terminated, in *c and its length in *len */
void emit_unit(char **c, size_t *len);
void emit_header(char **c, size_t *len);

/* each part's state as at the start, for the next unit (pecc compiles
 * several .pc files in one process) */
void parse_reset(void);
void check_reset(void);
void types_reset(void);
void emit_reset(void);
void diag_reset(void);

#endif
