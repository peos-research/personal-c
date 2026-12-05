/* For run/sendable.pc: pecc's own types.c (plain C, unchecked), what it
 * needs of the rest of pecc, and types built by hand. */
#include <stdarg.h>
#include <stdlib.h>

#include "../../../pc/types.c"

void *xalloc(size_t n)
{
    void *p = calloc(1, n ? n : 1);
    if (!p)
        abort();
    return p;
}

const char *fmt(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    int n = vsnprintf(NULL, 0, f, ap);
    va_end(ap);
    char *s = xalloc((size_t)n + 1);
    va_start(ap, f);
    vsnprintf(s, (size_t)n + 1, f, ap);
    va_end(ap);
    return s;
}

static struct type *t_int(void)
{
    struct type *t = type_new(TY_INT);
    t->spelling = "int";
    return t;
}

static struct type *t_ptr(struct type *base, int own, bool optional)
{
    struct type *t = type_ptr(base);
    t->own = own;
    t->optional = optional;
    return t;
}

static struct type *t_slice(struct type *base, int own)
{
    struct type *t = type_new(TY_SLICE);
    t->base = base;
    t->own = own;
    return t;
}

static struct type *t_array(struct type *base, long n)
{
    struct type *t = type_new(TY_ARRAY);
    t->base = base;
    t->arrlen = n;
    return t;
}

/* struct NAME, its fields given later (until then declared, not defined) */
static struct type *t_struct(const char *name)
{
    struct type *t = type_new(TY_STRUCT);
    t->tag = xalloc(sizeof *t->tag);
    t->tag->name = name;
    t->tag->kind = TY_STRUCT;
    return t;
}

static void t_field(struct type *s, const char *name, struct type *t)
{
    struct tagdef *d = s->tag;
    d->fields = realloc(d->fields, (size_t)(d->nfields + 1) * sizeof *d->fields);
    d->fields[d->nfields].name = name;
    d->fields[d->nfields++].type = t;
    d->complete = true;
}

/* one line: what types.c says of t */
static void t_show(struct type *t)
{
    struct thread_why why;
    printf("%s:", type_pc(t));
    if (type_sendable(t, &why))
        printf(" Sendable");
    else
        printf(" not Sendable (%s)", thread_why_text(&why));
    if (type_shareable(t, &why))
        printf(", Shareable\n");
    else
        printf(", not Shareable (%s)\n", thread_why_text(&why));
}
