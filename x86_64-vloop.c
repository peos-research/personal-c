/* x86-64 code generator for PECC: the loop vectorizer's AVX-512 half */
/* Included by x86_64-ir.c after the vectorizer (PECC-IR.md 7). Where a
   function's target has AVX-512 F, BW, DQ and VL (x86-64-v4), xv_loops
   asks xw_loop first; xv_loop's AVX2 code takes what it leaves.

   The loop: a header h whose only instruction compares the counter with a
   bound from outside (xv_form), then a region of blocks without a loop,
   entered from h alone, one edge back to it: ifs with and without else,
   nested. Each block has a predicate, the lanes that run it; a store in an
   if writes only those (a masked store), a load in one reads only those,
   a value joined after one is a blend. Checks that stop (Personal C's)
   bound the rounds as in xv_loop.

   Its values become ops (XWOp) in lanes of the bits each needs, found by
   what is known of the values (xw_rng): the low bits of + - * & | ^ <<
   come from the operands' low bits, >> and comparisons are done in the
   narrowest lanes their operands fit. Masks are mask registers, one bit a
   lane, whatever the lanes' width.

   L lanes a round, L * ew bits an op: more than a vector is several
   registers (parts). The rest of the rounds, fewer than L, is one more
   round under a mask (the tail), so the vector code does every round the
   loop has, and where nothing at run time can keep it from running, the
   loop as it was goes. What has to hold for the lanes to be right (arrays
   apart, a 32-bit counter's index not wrapping) is computed before the loop
   as IR; where it does not hold, no vector round runs. */

#define XW_MAXOPS 200
#define XW_MAXPART 4
#define XW_MAXRED 8
#define XW_MAXACC 64
#define XW_MAXAUX 24

enum { XZ_NONE, XZ_BCAST, XZ_KVEC, XZ_IV, XZ_LOAD, XZ_STORE, XZ_BIN, XZ_SHI, XZ_EXT, XZ_TRUNC, XZ_UN, XZ_SEL,
       XZ_FBIN, XZ_CVT, XZ_REV, XZ_TERN, XZ_M2V,
       XZ_CMP, XZ_FCMP, XZ_TEST, XZ_MBIN };
/* operations beyond the IR's and XB_'s: 32 low bits of 64-bit lanes
   multiplied to 64, unsigned and signed; b's complement and a; by
   variable counts */
enum { XC_UMUL32 = 1100, XC_SMUL32, XC_ANDN, XC_SHLV, XC_SHRV, XC_SARV, XC_ABS, XC_AVG,
       /* (the upper halves of 32-bit products by a constant; bytes in wider
          lanes: their sums, differences added up, products added in pairs) */
       XC_UMULH, XC_SMULH, XC_ADDB, XC_SADBW, XC_MADDUBS, XC_MADDWD };
/* XZ_KVEC's constants: vpshufb's order for a bswap; the lanes the other
   way round; the bits of 0 .. 15; the odd lanes of 32 bits; the places of
   the even, of the odd ones in two registers */
enum { XK_BSWAP, XK_REV, XK_POP, XK_ODD, XK_EVENS, XK_ODDS };

typedef struct XWOp {
    unsigned char kind, mask;       /* mask: the result is a mask */
    short op;
    unsigned char ew, sw;           /* the lanes' bits; the source's (XZ_EXT, XZ_TRUNC, XZ_CVT) */
    unsigned char z, sx, neg, inv;  /* z: zero outside k; sx: signed; neg: the lanes go down in memory; inv: made before the loop */
    int a, b, c, k;                 /* ops, -1 none; k: the mask it is done under */
    int arg;                        /* XZ_BCAST: aux index, -1 imm; memory: the base's, -1 rbp */
    int64_t imm;
    int nw;                         /* memory: the element's bits there (extended to ew) */
    int S, nx, disp;                /* memory: bytes from one round to the next; indexed by the negated counter */
    int obj;                        /* memory: the bytes [obj, ...) of a pair's object at disp (unused: 0) */
    uint64_t bm;                    /* XZ_LOAD: only these bytes of each lane are read (0: all) */
    int bk;                         /* its constant mask's register */
    int cr;                         /* XZ_STORE: 1 + the count (red's index) it is indexed by: k's lanes alone, side by side */
    int fold;                       /* XZ_LOAD: read by its one user itself, a memory operand */
    signed char reg[XW_MAXPART];
} XWOp;

/* a reduction: acc = acc op x, for each term, in the lanes of its mask */
enum { XR_BIN, XR_ORD, XR_MM, XR_SAD, XR_MADD, XR_DPB, XR_CNT };
typedef struct XWRed {
    int kind, op, ew, div;          /* div: lanes of the terms to one of the accumulator's */
    int fl, rmm;                    /* floating; xv_minmax's rmm */
    int swap;                       /* XR_ORD: x + s */
    int nt;
    struct { int x, y, m, sub; } t[4];
    signed char acc[XW_MAXPART];
    int aux;                        /* its start's; -1: imm */
    int64_t imm;
    int step;                       /* XR_CNT: what each lane adds (a pointer's: 1, 2, 4, 8) */
    int rw, sx;                     /* its result's bits (32, 64), sign-extended to them (a minimum of narrower lanes) */
} XWRed;

typedef struct XWProg {
    int v4;                         /* 1: this, not an XVProg (whose first member it is too) */
    int nops;
    XWOp op[XW_MAXOPS];
    int nred;
    XWRed red[XW_MAXRED];
    int naux, auxk[XW_MAXAUX];      /* aux: 0 the index of the first round, 1 the rounds, the rest; auxk: 1 a base (a general register), 2 a value for the lanes,
                                       3 a start in a general register, 4 one in a vector register */
    int L1, U, VB;                  /* lanes of the tail's round; the loop's: U * L1; a vector's bits */
    int down, rev;                  /* the index goes down; the lanes run from the last round to the first */
    int x, nx;                      /* an access is indexed by the counter, by its negation */
    int64_t crounds;                /* the rounds, when constant (-1) */
    int nreg, nkreg;
    int tmp, tmp2, tmp3;             /* temporaries: vector registers */
    int notail;                     /* R is a multiple of the lanes */
    int halves;                     /* the rounds left done without masks, L1 / 2, / 4 .. 1 of them at once */
    int ktop, kall;                 /* mask registers: the tail's last lanes (0 none); whether k7 is needed in the loop */
    int nsave;                      /* rbx, r12.. saved for it */
} XWProg;

static int *xw_frame_place(XWProg *p, int k, int *ext, int *bytes, int *masked)
{
    int j;
    for (j = 0; j < p->nops; j++)
        if ((p->op[j].kind == XZ_LOAD || p->op[j].kind == XZ_STORE) && p->op[j].arg < 0 && !p->op[j].cr && k-- == 0) {
            XWOp *o = &p->op[j];
            *ext = 0, *masked = o->k >= 0;
            *bytes = o->nx ? -o->S : o->S;
            return &o->disp;
        }
    return NULL;
}

/* ---- the analysis ---- */

/* an address: the sum of values from outside the loop (each times mult;
   ext: its low 32 bits sign-extended), coef * the counter, disp */
typedef struct XWTerm { int v, mult, ext; } XWTerm;
typedef struct XWAddr {
    int n;
    XWTerm t[4];
    int fp;                 /* + rbp */
    int64_t coef, disp;
    int cp, csx;            /* + ccf * cp, a header parameter that is not the counter (csx: its low 32 bits sign-extended) */
    int64_t ccf;
} XWAddr;

typedef struct XWAcc {
    IRIns *in;
    int blk, st, ok, op;
    XWAddr a;
    int base;               /* index into A->base */
    int sh;                 /* the load's element in op's lanes: from this bit on (a load with gaps) */
    const char *why;        /* why there is no op */
} XWAcc;

/* the lanes that run a block: a tree of conditions (par's lanes where cond
   is not 0, neg: is 0), or the lanes of several nodes (or) */
typedef struct XWNode { int par, cond, neg, op; int n, or[4]; } XWNode;

typedef struct XWA {
    IRFunc *f;
    XWProg *p;
    int h, i, iw;
    int nb, *blk;           /* the region's blocks, each after its predecessors */
    int *in;                /* block -> 1 + its place there, 0 outside */
    int *node;              /* the place's predicate */
    int nn, an;
    XWNode *nd;
    int *map[4], *mm[2];    /* value -> op + 1 in lanes of 8 .. 64 bits; as a mask, its complement */
    unsigned char *u, *s;   /* xw_rng's: 1 + the bits a value has; as a signed number of 32 bits */
    unsigned char *s6;      /* of 64 */
    unsigned char *zb;
    int needs, needz;       /* the counter's sign, zero extension is an index */
    int nacc;
    XWAcc acc[XW_MAXACC];
    int nbase;
    XWAddr base[16];        /* the accesses' invariant parts (disp and coef 0) */
    int aux[XW_MAXAUX], auxb[XW_MAXAUX];    /* aux: a value; auxb: 1 + a base's index instead */
    int curblk;
    XVA xva;                /* (xv_minmax's view) */
    unsigned char *zb1;
    int mmew, mmsx;         /* xw_mmval's lanes */
    int fp;                 /* floating sums in any order (#pragma omp simd reduction) */
    int taken;              /* whether the frame's address is taken (-1: not looked) */
    int nv0;                /* the function's values before */
    int baseval[16];        /* each base's value before the loop */
    int cpok;               /* xw_lin: an address may go by another parameter */
    int ncp;                /* those stepped by some lanes only (xw_cstep) */
    struct { int prm, node, step, w, sx, red; } cp[4];
} XWA;

static int xw_lg(int ew) { return ew == 8 ? 0 : ew == 16 ? 1 : ew == 32 ? 2 : 3; }

static int xw_outside(XWA *A, int v)
{
    int b = A->f->v[ir_res(A->f, v)].block;
    return b != A->h && !A->in[b];
}

static int xw_newop(XWA *A, int kind, int ew)
{
    XWProg *p = A->p;
    XWOp *o;
    if (p->nops >= XW_MAXOPS)
        return xv_vno("more vector ops than XW_MAXOPS");
    o = &p->op[p->nops];
    memset(o, 0, sizeof *o);
    o->kind = kind, o->ew = ew, o->a = o->b = o->c = o->k = o->arg = -1;
    return p->nops++;
}

static int xw_op2(XWA *A, int kind, int op, int ew, int a, int b)
{
    int o;
    if (a < 0 || b < -1 || (o = xw_newop(A, kind, ew)) < 0)
        return -1;
    A->p->op[o].op = op, A->p->op[o].a = a, A->p->op[o].b = b;
    return o;
}

static int xw_bc(XWA *A, int64_t c, int ew)
{
    int o, k;
    if (ew < 64)
        c = (int64_t)((uint64_t)c << (64 - ew)) >> (64 - ew);
    for (k = 0; k < A->p->nops; k++)
        if (A->p->op[k].kind == XZ_BCAST && A->p->op[k].arg < 0 && A->p->op[k].ew == ew && A->p->op[k].imm == c)
            return k;
    if ((o = xw_newop(A, XZ_BCAST, ew)) >= 0)
        A->p->op[o].imm = c;
    return o;
}

static int xw_kvec(XWA *A, int op, int ew)
{
    int o, k;
    for (k = 0; k < A->p->nops; k++)
        if (A->p->op[k].kind == XZ_KVEC && A->p->op[k].op == op && A->p->op[k].ew == ew)
            return k;
    if ((o = xw_newop(A, XZ_KVEC, ew)) >= 0)
        A->p->op[o].op = op;
    return o;
}

static int xw_auxof(XWA *A, int v, int base, int kind)
{
    XWProg *p = A->p;
    int k;
    v = v ? ir_res(A->f, v) : 0;
    for (k = 2; k < p->naux; k++)
        if (p->auxk[k] == kind && A->aux[k] == v && A->auxb[k] == base)
            return k;
    if (p->naux >= XW_MAXAUX)
        return xv_vno("more loop invariants than XW_MAXAUX");
    A->aux[k] = v, A->auxb[k] = base, p->auxk[k] = kind;
    p->naux++;
    return k;
}

/* what is known of integer value v: *u, its bits (v < 2^u, as 64 bits),
   *s, the bits it needs as a signed number of its low w (32, 64) bits */
static void xw_rng(XWA *A, int v, int w, int *u, int *s);

static int xw_min(int a, int b) { return a < b ? a : b; }
static int xw_max(int a, int b) { return a > b ? a : b; }

static void xw_rng1(XWA *A, int v, int *u, int *s, int *s6)
{
    IRFunc *f = A->f;
    IRIns *d;
    int64_t c;
    int ua, ub, sa, sb, w;
    v = ir_res(f, v);
    *u = 64, *s = 32, *s6 = 64;
    if (!v)
        return;
    if (A->u[v]) {
        *u = A->u[v] - 1, *s = A->s[v], *s6 = A->s6[v];
        return;
    }
    if (f->v[v].t != IRT_I64)
        return;
    A->u[v] = 65, A->s[v] = 32, A->s6[v] = 64;
    d = ir_def(f, v);
    if (ir_constv(f, v, &c)) {
        int64_t x = c < 0 ? ~c : c, y = (int32_t)c < 0 ? ~(int64_t)(int32_t)c : (int32_t)c;
        *u = 0;
        while (*u < 64 && (uint64_t)c >> *u)
            ++*u;
        for (*s6 = 1; x; x >>= 1)
            ++*s6;
        for (*s = 1; y; y >>= 1)
            ++*s;
    } else if (!d || xw_outside(A, v)) {
        *u = A->zb[v];
        if (!d && !xw_outside(A, v) && f->v[v].block != A->h) {
            /* (a value joined in the region: its arguments') */
            IRBlock *B = &f->b[f->v[v].block];
            int k, q, e, mu = 0, ms = 0, m6 = 0;
            for (k = 0; k < B->nparam && B->param[k] != v; k++)
                ;
            for (q = 0; q < B->npred; q++)
                for (e = 0; e < 2; e++) {
                    IRBlock *P = &f->b[B->pred[q]];
                    if (e >= (P->term == IRT_CBR ? 2 : P->term == IRT_BR ? 1 : 0) || P->succ[e].to != f->v[v].block
                        || k >= P->succ[e].nargs)
                        continue;
                    xw_rng1(A, P->succ[e].args[k], &ua, &sa, &sb);
                    mu = xw_max(mu, ua), ms = xw_max(ms, sa), m6 = xw_max(m6, sb);
                }
            if (mu)
                *u = xw_min(*u, mu), *s = ms, *s6 = m6;
        }
    } else {
        w = d->w ? d->w : 64;
#define XW_R(x, uu, ss) xw_rng(A, x, w <= 32 ? 32 : 64, uu, ss)
        switch (d->op) {
        case IR_LOAD:
            *u = w;
            break;
        case IR_ICMP: case IR_FCMP:
            *u = 1;
            break;
        case IR_POPCNT: case IR_LZCNT: case IR_TZCNT:
            *u = w == 64 ? 7 : w == 32 ? 6 : 5;
            break;
        case IR_ZEXT:
            XW_R(d->a, &ua, &sa);
            *u = xw_min(w, ua);
            if (w == 32)
                *s = sa;
            break;
        case IR_SEXT:
            xw_rng1(A, d->a, &ua, &sa, &sb);
            if (ua < w)
                *u = ua;
            else if (w == 32)
                *u = 64, *s = sa, *s6 = sa;
            else
                *u = 64, *s = xw_min(w, 32), *s6 = w;
            break;
        case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR: {
            int ss = w == 64 ? 64 : 32;
            if (w != 32 && w != 64) {
                *u = w;
                break;
            }
            XW_R(d->a, &ua, &sa), XW_R(d->b, &ub, &sb);
            *u = w;
            if (d->op == IR_ADD || d->op == IR_SUB) {
                if (d->op == IR_ADD)
                    *u = xw_min(w, xw_max(ua, ub) + 1);
                ss = xw_max(sa, sb) + 1;
            } else if (d->op == IR_MUL)
                *u = xw_min(w, ua + ub), ss = sa + sb;
            else if (d->op == IR_AND)
                *u = xw_min(w, xw_min(ua, ub)), ss = xw_max(sa, sb);
            else
                *u = xw_min(w, xw_max(ua, ub)), ss = xw_max(sa, sb);
            if (w == 64)
                *s6 = xw_min(64, ss);
            else
                *s = xw_min(32, ss);
            if (w == 64 && *s6 < 32)
                *s = *s6;
            break;
        }
        case IR_SHL: case IR_LSHR: case IR_ASHR: {
            int ss;
            if ((w != 32 && w != 64) || !ir_constv(f, d->b, &c) || c < 0 || c >= w) {
                *u = w;
                break;
            }
            XW_R(d->a, &ua, &sa);
            ua = xw_min(ua, w);
            if (d->op == IR_SHL)
                *u = xw_min(w, ua + (int)c), ss = sa + (int)c;
            else if (d->op == IR_LSHR)
                *u = xw_max(0, ua - (int)c), ss = w;
            else
                *u = ua < w ? xw_max(0, ua - (int)c) : w, ss = xw_max(1, sa - (int)c);
            if (w == 64) {
                *s6 = xw_min(64, ss);
                if (*s6 < 32)
                    *s = *s6;
            } else
                *s = xw_min(32, ss);
            break;
        }
        case IR_SELECT: {
            int s1, s2;
            xw_rng1(A, d->b, &ua, &sa, &s1), xw_rng1(A, d->c, &ub, &sb, &s2);
            *u = xw_max(ua, ub), *s = xw_max(sa, sb), *s6 = xw_max(s1, s2);
            if (w < *u)
                *u = w;
            break;
        }
        default:
            *u = xw_min(64, ir_zbits(f, v));
            break;
        }
#undef XW_R
    }
    if (*u < 32)
        *s = xw_min(*s, *u + 1);
    if (*u < 64)
        *s6 = xw_min(*s6, *u + 1);
    A->u[v] = *u + 1, A->s[v] = *s, A->s6[v] = *s6;
}

static void xw_rng(XWA *A, int v, int w, int *u, int *s)
{
    int s1, s6;
    xw_rng1(A, v, u, &s1, &s6);
    *s = w == 32 ? s1 : s6;
}

/* address arithmetic: value v (64 bits) times mult added to *E; 0 when it
   is not the counter's multiple, constants and values from outside */
static int xw_term(XWA *A, XWAddr *E, int v, int64_t mult, int ext)
{
    int k;
    int64_t c;
    v = ir_res(A->f, v);
    if (ir_constv(A->f, v, &c)) {
        E->disp += mult * (ext ? (int32_t)c : c);
        return 1;
    }
    for (k = 0; k < E->n; k++)
        if (E->t[k].v == v && E->t[k].ext == ext) {
            if (!(E->t[k].mult += (int)mult))
                E->t[k] = E->t[--E->n];
            return 1;
        }
    if (E->n == 4 || mult != (int)mult)
        return 0;
    E->t[E->n].v = v, E->t[E->n].mult = (int)mult, E->t[E->n++].ext = ext;
    return 1;
}

static int xw_lin(XWA *A, XWAddr *E, int v, int64_t mult, int sx, int depth)
{
    IRFunc *f = A->f;
    IRIns *d;
    int64_t c;
    int w = sx ? 32 : 64;
    v = ir_res(f, v);
    if (!v || depth > 8 || mult > 1 << 20 || mult < -(1 << 20))
        return 0;
    if (v == A->i) {
        if (sx ? A->iw != 32 : 0)
            return 0;
        if (sx)
            A->needs = 1;
        else if (A->iw == 32)
            A->needz = 1;
        E->coef += mult;
        return 1;
    }
    if (xw_outside(A, v) || ir_constv(f, v, &c))
        return f->v[v].t == IRT_I64 && xw_term(A, E, v, mult, sx);
    d = ir_def(f, v);
    if (!d && A->cpok && f->v[v].block == A->h && (!E->cp || (E->cp == v && E->csx == sx))) {
        E->cp = v, E->csx = sx, E->ccf += mult;
        return 1;
    }
    if (!d)
        return 0;
    if (!sx && d->op == IR_SEXT && d->w == 32)
        return xw_lin(A, E, d->a, mult, 1, depth + 1);
    if (!sx && d->op == IR_ZEXT && d->w == 32 && ir_res(f, d->a) == A->i && A->iw == 32) {
        A->needz = 1;
        E->coef += mult;
        return 1;
    }
    /* (an int's sum, shift or product under its sign extension: overflow
       is undefined, as in xv_stride) */
    if (d->w != w)
        return 0;
    switch (d->op) {
    case IR_ADD:
        return xw_lin(A, E, d->a, mult, sx, depth + 1) && xw_lin(A, E, d->b, mult, sx, depth + 1);
    case IR_SUB:
        return xw_lin(A, E, d->a, mult, sx, depth + 1) && xw_lin(A, E, d->b, -mult, sx, depth + 1);
    case IR_SHL:
        return ir_constv(f, d->b, &c) && c >= 0 && c < 16 && xw_lin(A, E, d->a, mult << c, sx, depth + 1);
    case IR_MUL:
        return ir_constv(f, d->b, &c) && c > -4096 && c < 4096 && xw_lin(A, E, d->a, mult * c, sx, depth + 1);
    }
    return 0;
}

static int xw_edge(XWA *A, int b, int e);

/* whether node x's lanes and node y's are never the same: one is under a
   condition whose other way the other is under */
static int xw_apart(XWA *A, int x, int y)
{
    int a, b, k;
    for (a = x; a; a = A->nd[a].par) {
        if (A->nd[a].n) {
            for (k = 0; k < A->nd[a].n && xw_apart(A, A->nd[a].or[k], y); k++)
                ;
            if (k == A->nd[a].n)
                return 1;
            continue;
        }
        for (b = y; b; b = A->nd[b].par)
            if (!A->nd[b].n && A->nd[a].par == A->nd[b].par && A->nd[a].cond == A->nd[b].cond && A->nd[a].neg != A->nd[b].neg)
                return 1;
    }
    return 0;
}

/* whether value v at the end of the round is prm, or inc in node's lanes */
static int xw_cnext(XWA *A, int v, int prm, int inc, int node, int depth)
{
    IRFunc *f = A->f;
    IRBlock *B;
    int k, j, e, bi = f->v[v].block;
    if (f->v[v].kind == 0 || !A->in[bi] || depth > 8)
        return 0;
    B = &f->b[bi];
    for (k = 0; k < B->nparam && B->param[k] != v; k++)
        ;
    for (j = 0; j < B->npred; j++) {
        int pb = B->pred[j];
        if (!A->in[pb])
            return 0;
        for (e = 0; e < (f->b[pb].term == IRT_CBR ? 2 : 1); e++) {
            int x, n;
            if (f->b[pb].succ[e].to != bi)
                continue;
            x = ir_res(f, f->b[pb].succ[e].args[k]), n = xw_edge(A, pb, e);
            if (x == inc ? n != node : x == prm ? !xw_apart(A, n, node) : !xw_cnext(A, x, prm, inc, node, depth + 1))
                return 0;
        }
    }
    return 1;
}

/* store ac goes by a header parameter (if (c) d[k++] = x; *d++ = x): one
   changed only by a constant step in the lanes of ac's block, each step
   the element's bytes, and read by nothing else */
static int xw_cstep(XWA *A, XWAcc *ac)
{
    IRFunc *f = A->f;
    IRBlock *H = &f->b[A->h];
    XWAddr *E = &ac->a;
    int prm = E->cp, node = A->node[A->in[ac->blk] - 1], k, j, q, e, inc = 0, next = 0, ok = 0, w = 0;
    int64_t step = 0;
    char *t;
    if (f->v[prm].t != IRT_I64 || !node || (E->ccf != 1 && E->ccf != 2 && E->ccf != 4 && E->ccf != 8))
        return 0;
    for (k = 0; k < H->nparam && H->param[k] != prm; k++)
        ;
    for (q = 0; q < A->nb; q++)
        for (e = 0; e < (f->b[A->blk[q]].term == IRT_CBR ? 2 : 1); e++)
            if (f->b[A->blk[q]].succ[e].to == A->h)
                next = ir_res(f, f->b[A->blk[q]].succ[e].args[k]);
    /* t: 1 prm, 2 an address made of it, 4 its next value */
    t = pecc_mallocz(f->nvals);
    t[prm] = 1;
#define XW_T(x) ((x) ? t[ir_res(f, x)] : 0)
    for (q = 0; q < A->nb; q++) {
        IRBlock *B = &f->b[A->blk[q]];
        for (j = 0; j < B->nins; j++) {
            IRIns *d = &B->ins[j];
            int any = XW_T(d->a) | XW_T(d->b) | XW_T(d->c) | (d->m.kind == IRA_VAL ? XW_T(d->m.base) : 0) | XW_T(d->m.index);
            if (d->op == IR_NOP || !any)
                continue;
            if (d->op == IR_STORE) {
                if (XW_T(d->a))
                    goto out;
                continue;       /* (its address is xw_addr's to know) */
            }
            if (XW_T(d->c) || d->m.kind != IRA_NONE)
                goto out;
            if (d->op == IR_ADD && !inc && ((XW_T(d->a) == 1 && ir_constv(f, d->b, &step)) || (XW_T(d->b) == 1 && ir_constv(f, d->a, &step)))
                && (d->w == 64) == !E->csx && A->node[q] == node && (d->w == 64 ? step : (int32_t)step) * E->ccf == ac->in->w / 8) {
                /* (the step; the address may be made of it as well) */
                inc = d->dst, w = d->w;
                t[inc] = 4;
                continue;
            }
            if (d->op != IR_ADD && d->op != IR_SUB && d->op != IR_SHL && d->op != IR_MUL && d->op != IR_SEXT)
                goto out;
            t[d->dst] = 2;
        }
        if (B->term == IRT_CBR && XW_T(B->cond))
            goto out;
        for (e = 0; e < (B->term == IRT_CBR ? 2 : 1); e++)
            for (j = 0; j < B->succ[e].nargs; j++)
                if (XW_T(B->succ[e].args[j]) == 2)
                    goto out;
    }
    if (!inc || !next || !xw_cnext(A, next, prm, inc, node, 0))
        goto out;
    /* what reads prm or inc through a block's parameter: that is prm's
       next value alone */
    for (k = 0; k < 8; k++)
        for (q = 0; q < A->nb; q++) {
            IRBlock *B = &f->b[A->blk[q]];
            for (e = 0; e < (B->term == IRT_CBR ? 2 : 1); e++)
                for (j = 0; j < B->succ[e].nargs; j++)
                    if (XW_T(B->succ[e].args[j]) && B->succ[e].to != A->h && f->b[B->succ[e].to].term != IRT_STOP)
                        t[f->b[B->succ[e].to].param[j]] = 8;
        }
    for (q = 0; q < A->nb; q++) {
        IRBlock *B = &f->b[A->blk[q]];
        for (j = 0; j < B->nins; j++) {
            IRIns *d = &B->ins[j];
            if (d->op != IR_NOP && ((XW_T(d->a) | XW_T(d->b) | XW_T(d->c) | (d->m.kind == IRA_VAL ? XW_T(d->m.base) : 0) | XW_T(d->m.index)) & 8))
                goto out;
        }
        if (B->term == IRT_CBR && XW_T(B->cond))
            goto out;
        for (e = 0; e < (B->term == IRT_CBR ? 2 : 1); e++)
            for (j = 0; j < B->succ[e].nargs; j++)
                if (XW_T(B->succ[e].args[j]) && B->succ[e].to == A->h && H->param[j] != prm)
                    goto out;
    }
    for (k = 0; k < A->ncp && A->cp[k].prm != prm; k++)
        ;
    if (k == A->ncp) {
        if (k == 4)
            goto out;
        A->cp[k].prm = prm, A->cp[k].node = node, A->cp[k].step = (int)step, A->cp[k].w = w, A->cp[k].sx = E->csx, A->cp[k].red = -1;
        A->ncp++;
    }
    ok = 1;
out:
    pecc_free(t);
    return ok;
#undef XW_T
}

/* load or store d's address; ac->ok */
static void xw_addr(XWA *A, XWAcc *ac)
{
    IRIns *d = ac->in;
    XWAddr *E = &ac->a;
    int k, j, n0 = A->needs, z0 = A->needz;
    int64_t S;
    memset(E, 0, sizeof *E);
    if (d->vol || (d->w != 8 && d->w != 16 && d->w != 32 && d->w != 64) || (d->m.kind != IRA_VAL && d->m.kind != IRA_FP)
        || d->m.rel.sym)
        return;
    E->fp = d->m.kind == IRA_FP;
    E->disp = d->m.disp;
    A->cpok = ac->st;
    if ((d->m.kind == IRA_VAL && !xw_lin(A, E, d->m.base, 1, 0, 0))
        || (d->m.index && !xw_lin(A, E, d->m.index, d->m.scale, 0, 0))
        || E->disp != (int)E->disp || (!E->n && !E->fp && !E->cp)) {
        A->needs = n0, A->needz = z0;
        return;
    }
    if (E->cp) {
        if (E->coef || !xw_cstep(A, ac)) {
            A->needs = n0, A->needz = z0;
            return;
        }
    } else {
        /* (1, 2, 4 or 8 bytes a round, up or down: a lane's) */
        S = E->coef < 0 ? -E->coef : E->coef;
        if (!S || S > 8 || (S & (S - 1))) {
            A->needs = n0, A->needz = z0;
            return;
        }
    }
    if (E->fp && (E->n > 1 || (E->n && E->t[0].mult != 1 && E->t[0].mult != 2 && E->t[0].mult != 4 && E->t[0].mult != 8))) {
        A->needs = n0, A->needz = z0;
        return;
    }
    /* its base, the terms in one order */
    for (k = 1; k < E->n; k++)
        for (j = k; j > 0 && (E->t[j].v < E->t[j - 1].v || (E->t[j].v == E->t[j - 1].v && E->t[j].ext < E->t[j - 1].ext)); j--) {
            XWTerm t = E->t[j];
            E->t[j] = E->t[j - 1], E->t[j - 1] = t;
        }
    for (k = 0; k < A->nbase; k++) {
        XWAddr *B = &A->base[k];
        if (B->n != E->n || B->fp != E->fp)
            continue;
        for (j = 0; j < E->n && B->t[j].v == E->t[j].v && B->t[j].mult == E->t[j].mult && B->t[j].ext == E->t[j].ext; j++)
            ;
        if (j == E->n)
            break;
    }
    if (k == A->nbase) {
        if (k == (int)(sizeof A->base / sizeof A->base[0]))
            return;
        A->base[A->nbase] = *E;
        A->base[k].coef = A->base[k].disp = A->base[k].ccf = 0, A->base[k].cp = 0;
        A->nbase++;
    }
    ac->base = k;
    ac->ok = 1;
}

/* access ac's base's place in aux (-1 rbp alone); -2: too many. *disp the
   displacement from it: an array of the frame with an index from outside
   has its own address made (IR_ADDR: the frame's compaction moves it) */
static int xw_basearg(XWA *A, XWAcc *ac, int *disp)
{
    int b = ac->base, r;
    XWAddr *B = &A->base[b];
    if (B->fp && !B->n)
        return -1;
    if (B->fp) {
        for (r = 0; A->acc[r].base != b || !A->acc[r].ok || A->acc[r].a.disp != ac->a.disp; r++)
            ;
        *disp = 0;
        r = xw_auxof(A, 0, 1 + 100 + r, 1);
        return r < 0 ? -2 : r;
    }
    if (!B->fp && B->n == 1 && B->t[0].mult == 1 && !B->t[0].ext)
        r = xw_auxof(A, B->t[0].v, 0, 1);
    else
        r = xw_auxof(A, 0, 1 + b, 1);
    return r < 0 ? -2 : r;
}

static XWAcc *xw_accof(XWA *A, IRIns *d)
{
    int k;
    for (k = 0; k < A->nacc; k++)
        if (A->acc[k].in == d)
            return &A->acc[k];
    return NULL;
}

static int xw_val(XWA *A, int v, int ew);
static int xw_fval(XWA *A, int v, int w);
static int xw_mask(XWA *A, int v, int neg);
static int xw_cls(XWA *A, int v, int w);
static int xw_loadval(XWA *A, IRIns *d, int ew);

/* a new predicate node */
static int xw_node(XWA *A, int par, int cond, int neg)
{
    int k;
    for (k = 1; k < A->nn; k++)
        if (!A->nd[k].n && A->nd[k].par == par && A->nd[k].cond == cond && A->nd[k].neg == neg)
            return k;
    IR_GROW(A->nd, A->nn, A->an);
    memset(&A->nd[A->nn], 0, sizeof *A->nd);
    A->nd[A->nn].par = par, A->nd[A->nn].cond = cond, A->nd[A->nn].neg = neg, A->nd[A->nn].op = -2;
    return A->nn++;
}

/* the lanes of edge e of region block b */
static int xw_edge(XWA *A, int b, int e)
{
    IRBlock *B = &A->f->b[b];
    int n = A->node[A->in[b] - 1];
    if (B->term != IRT_CBR || A->f->b[B->succ[!e].to].term == IRT_STOP)
        return n;
    return xw_node(A, n, ir_res(A->f, B->cond), e);
}

/* a node's lanes as a mask op, -1: every lane, -2: not vectorizable */
static int xw_nodeop(XWA *A, int n)
{
    XWNode *N = &A->nd[n];
    int m, k, q, r;
    if (N->op != -2)
        return N->op;
    if (N->n) {
        for (m = -1, k = 0; k < A->nd[n].n; k++) {
            if ((q = xw_nodeop(A, A->nd[n].or[k])) < 0)
                return -2;
            if (m < 0)
                m = q;
            else {
                if ((r = xw_op2(A, XZ_MBIN, IR_OR, 0, m, q)) < 0)
                    return -2;
                A->p->op[r].mask = 1, m = r;
            }
        }
    } else {
        int P = xw_nodeop(A, N->par);
        if (P == -2 || (m = xw_mask(A, A->nd[n].cond, A->nd[n].neg)) < 0)
            return -2;
        if (P >= 0) {
            if ((r = xw_op2(A, XZ_MBIN, IR_AND, 0, P, m)) < 0)
                return -2;
            A->p->op[r].mask = 1, m = r;
        }
    }
    return A->nd[n].op = m;
}

/* node n's lanes given that its parent's (which hold every lane that
   matters, node top) run: its condition alone where that is its parent */
static int xw_nodeop_in(XWA *A, int n, int top)
{
    XWNode *N = &A->nd[n];
    if (n && !N->n && N->par == top && N->op == -2)
        return xw_mask(A, N->cond, N->neg);
    return xw_nodeop(A, n);
}

/* the lanes of the block an instruction is in, for an operation that may
   raise a floating exception or a fault */
static int xw_blkmask(XWA *A, IRIns *d)
{
    int b = A->in[A->f->v[d->dst].block];
    return b ? xw_nodeop(A, A->node[b - 1]) : -1;
}

/* op o of sw bits in lanes of ew */
static int xw_ext(XWA *A, int o, int sw, int ew, int sx)
{
    int e;
    if (o < 0 || sw == ew)
        return o;
    if (A->p->op[o].kind == XZ_BCAST && A->p->op[o].arg < 0) {
        int64_t c = A->p->op[o].imm;
        if (!sx)
            c = (int64_t)((uint64_t)c << (64 - sw) >> (64 - sw));
        return xw_bc(A, c, ew);
    }
    if ((e = xw_op2(A, XZ_EXT, 0, ew, o, -1)) >= 0)
        A->p->op[e].sw = sw, A->p->op[e].sx = sx;
    return e;
}

static int xw_trunc(XWA *A, int o, int sw, int ew)
{
    int e;
    if (o < 0 || sw == ew)
        return o;
    if (A->p->op[o].kind == XZ_BCAST && A->p->op[o].arg < 0)
        return xw_bc(A, A->p->op[o].imm, ew);
    if ((e = xw_op2(A, XZ_TRUNC, 0, ew, o, -1)) >= 0)
        A->p->op[e].sw = sw;
    return e;
}

static int xw_shi(XWA *A, int op, int ew, int a, int64_t c)
{
    int o;
    if (!c)
        return a;
    if (ew == 8) {
        /* (bytes: shifted as words, the bits from the next byte cleared) */
        int k;
        if ((o = xw_op2(A, XZ_SHI, op, 16, a, -1)) < 0)
            return -1;
        A->p->op[o].imm = c, A->p->op[o].ew = 8, A->p->op[o].sw = 16;
        k = xw_bc(A, op == IR_SHL ? 0xff << c : 0xff >> c, 8);
        return k < 0 ? -1 : xw_op2(A, XZ_BIN, IR_AND, 8, o, k);
    }
    if ((o = xw_op2(A, XZ_SHI, op, ew, a, -1)) >= 0)
        A->p->op[o].imm = c;
    return o;
}

/* the upper halves of a's 32-bit lanes times constant k (op XC_UMULH,
   XC_SMULH) */
static int xw_mulh(XWA *A, int op, int a, int64_t k)
{
    int b, m, o;
    if (a < 0 || (b = xw_bc(A, k, 32)) < 0 || (m = xw_kvec(A, XK_ODD, 32)) < 0 || (o = xw_op2(A, XZ_BIN, op, 32, a, b)) < 0)
        return -1;
    A->p->op[o].c = m;
    return o;
}

/* a value joined in the region (a block's parameter): each way in's value
   where it is the way */
static int xw_join(XWA *A, int v, int ew, int fl)
{
    IRFunc *f = A->f;
    int bi = f->v[v].block, k, q, e, n = 0, r, en[4], ev[4], top;
    IRBlock *B = &f->b[bi];
    for (k = 0; k < B->nparam && B->param[k] != v; k++)
        ;
    if (k == B->nparam || !A->in[bi])
        return xv_vno("a header parameter not the counter read in the body (a recurrence, a second induction)");
    for (q = 0; q < B->npred; q++) {
        int pb = B->pred[q];
        for (e = 0; e < q && B->pred[e] != pb; e++)
            ;
        if (e < q)
            continue;       /* (both its ways, looked at then) */
        for (e = 0; e < (f->b[pb].term == IRT_CBR ? 2 : 1); e++)
            if (f->b[pb].succ[e].to == bi) {
                if (n == 4)
                    return xv_vno("a value joined of more than four ways");
                en[n] = xw_edge(A, pb, e), ev[n++] = f->b[pb].succ[e].args[k];
            }
    }
    top = A->node[A->in[bi] - 1];
    for (r = -1, k = n - 1; k >= 0; k--) {
        int x = fl ? xw_fval(A, ev[k], ew) : xw_val(A, ev[k], ew), m, o;
        if (x < 0)
            return -1;
        if (r < 0) {
            r = x;
            continue;
        }
        if (r == x)
            continue;
        if ((m = xw_nodeop_in(A, en[k], top)) < 0)
            return m == -1 ? xv_vno("a value joined of ways not told apart") : -1;
        if ((o = xw_op2(A, XZ_SEL, 0, ew, m, x)) < 0)
            return -1;
        A->p->op[o].c = r;
        r = o;
    }
    return r;
}

/* the narrowest lanes, of ew bits or more, integer value v of w bits fits
   (*sx: as a signed number, else as an unsigned one) */
static int xw_fit(XWA *A, int v, int w, int ew, int *sx, int sgn)
{
    int u, s, m;
    xw_rng(A, v, w, &u, &s);
    for (m = ew; m < w; m *= 2) {
        if (u <= m && !sgn) {
            *sx = 0;
            return m;
        }
        if (s <= m && sgn) {
            *sx = 1;
            return m;
        }
    }
    *sx = sgn;
    return w;
}

/* whether op's value already is in lanes of ew bits */
static int xw_has(XWA *A, int v, int ew)
{
    return A->map[xw_lg(ew)][ir_res(A->f, v)] != 0;
}

/* v's instruction in the loop when it is op of w bits, else NULL */
static IRIns *xw_is(XWA *A, int v, int op, int w)
{
    IRIns *d;
    v = ir_res(A->f, v);
    if (!v || xw_outside(A, v) || !(d = ir_def(A->f, v)) || d->op != op || d->w != w)
        return NULL;
    return d;
}

/* d = d->a >> c as an instruction of its own: an average rounded up, a
   bswap of 16 bits, the upper half of a product by a constant (a division
   by one); -2: none of these */
static int xw_shpat(XWA *A, IRIns *d, int c, int ew)
{
    IRFunc *f = A->f;
    IRIns *x, *y;
    int64_t k;
    int a, b, q, u, s, ub, sb, m, o;
    if (c == 1 && (x = xw_is(A, d->a, IR_ADD, d->w))) {
        /* (a + b) + 1, (a + 1) + b */
        for (q = 0; q < 2; q++) {
            int p1 = ir_res(f, q ? x->b : x->a), p2 = ir_res(f, q ? x->a : x->b);
            if (!(y = xw_is(A, p1, IR_ADD, d->w)))
                continue;
            if (ir_constv(f, p2, &k) && k == 1)
                a = y->a, b = y->b;
            else if (ir_constv(f, y->b, &k) && k == 1)
                a = y->a, b = p2;
            else
                continue;
            xw_rng(A, a, 64, &u, &s), xw_rng(A, b, 64, &ub, &sb);
            u = xw_max(u, ub);
            m = u <= 8 ? 8 : 16;
            if (u > 16 || (a = xw_val(A, a, m)) < 0 || (b = xw_val(A, b, m)) < 0)
                continue;
            if ((o = xw_op2(A, XZ_BIN, XC_AVG, m, a, b)) < 0)
                return -1;
            return m < ew ? xw_ext(A, o, m, ew, 0) : xw_trunc(A, o, m, ew);
        }
    }
    if (d->op == IR_LSHR && c == 16 && d->w == 32 && (x = xw_is(A, d->a, IR_BSWAP, 32))) {
        xw_rng(A, x->a, 64, &u, &s);
        if (u <= 16) {
            if ((a = xw_val(A, x->a, 16)) < 0 || (b = xw_kvec(A, XK_BSWAP, 16)) < 0)
                return -1;
            o = xw_op2(A, XZ_UN, IR_BSWAP, 16, a, b);
            return 16 < ew ? xw_ext(A, o, 16, ew, 0) : xw_trunc(A, o, 16, ew);
        }
    }
    if (d->op == IR_LSHR && c >= 32 && d->w == 64 && (x = xw_is(A, d->a, IR_MUL, 64))) {
        a = x->a, b = x->b;
        if (ir_constv(f, a, &k))
            a = x->b;
        else if (!ir_constv(f, b, &k))
            return -2;
        xw_rng(A, a, 64, &u, &s);
        if (u > 32 || (uint64_t)k >> 32)
            return -2;
        if ((o = xw_mulh(A, XC_UMULH, xw_val(A, a, 32), k)) < 0)
            return -1;
        o = xw_shi(A, IR_LSHR, 32, o, c - 32);
        return 32 < ew ? xw_ext(A, o, 32, ew, 0) : xw_trunc(A, o, 32, ew);
    }
    return -2;
}

/* whether v is x, a constant or a choice of such */
static int xw_armof(XWA *A, int v, int x, int depth)
{
    IRIns *d;
    int64_t c;
    v = ir_res(A->f, v);
    if (v == x || ir_constv(A->f, v, &c))
        return 1;
    d = xw_outside(A, v) ? NULL : ir_def(A->f, v);
    return d && d->op == IR_SELECT && depth < 3 && xw_armof(A, d->b, x, depth + 1) && xw_armof(A, d->c, x, depth + 1);
}

/* integer value v, its low ew bits, in lanes of ew; -1: not vectorizable */
static int xw_val0(XWA *A, int v, int ew)
{
    IRFunc *f = A->f;
    XWProg *p = A->p;
    IRIns *d;
    int64_t c;
    int o, x, y, u, s, m, sx = 0;
    if (f->v[v].t == IRT_F64)
        return xv_vno("a floating value read as an integer");
    if (f->v[v].t != IRT_I64)
        return xv_vno("a value of another class (vector)");
    if (v == A->i) {
        if (ew < 32)
            return xw_trunc(A, xw_val(A, v, 32), 32, ew);
        if (ew == 64 && A->iw == 32)
            A->needz = 1;
        return xw_newop(A, XZ_IV, ew);
    }
    if (ir_constv(f, v, &c))
        return xw_bc(A, c, ew);
    if (xw_outside(A, v)) {
        if ((x = xw_auxof(A, v, 0, 2)) < 0 || (o = xw_newop(A, XZ_BCAST, ew)) < 0)
            return -1;
        p->op[o].arg = x;
        return o;
    }
    d = ir_def(f, v);
    if (!d)
        return xw_join(A, v, ew, 0);
    switch (d->op) {
    case IR_ICMP: case IR_FCMP: {
        /* 1 or 0 */
        if ((m = xw_mask(A, v, 0)) < 0 || (x = xw_bc(A, 1, ew)) < 0)
            return -1;
        if ((o = xw_op2(A, XZ_M2V, 0, ew, x, -1)) >= 0)
            p->op[o].k = m, p->op[o].z = 1;
        return o;
    }
    case IR_LOAD:
        return xw_loadval(A, d, ew);
    case IR_SEXT:
        if (d->w >= ew)
            return xw_val(A, d->a, ew);
        if (ir_res(f, d->a) == A->i && d->w == 32 && A->iw == 32 && ew == 64) {
            A->needs = 1;
            return xw_newop(A, XZ_IV, 64);
        }
        return xw_ext(A, xw_val(A, d->a, d->w), d->w, ew, 1);
    case IR_ZEXT:
        if (d->w >= ew)
            return xw_val(A, d->a, ew);
        xw_rng(A, d->a, 64, &u, &s);
        if (u <= d->w)
            return xw_val(A, d->a, ew);
        return xw_ext(A, xw_val(A, d->a, d->w), d->w, ew, 0);
    }
    if (d->w < ew && d->op != IR_SELECT && d->op != IR_FTOSI) {
        /* (an operation's result is zero-extended from its width) */
        if (d->w != 8 && d->w != 16 && d->w != 32)
            return xv_vnop("an operation the lanes do not have:", d->op);
        return xw_ext(A, xw_val(A, v, d->w), d->w, ew, 0);
    }
    switch (d->op) {
    case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR:
        if ((x = xw_val(A, d->a, ew)) < 0 || (y = xw_val(A, d->b, ew)) < 0)
            return -1;
        return xw_op2(A, XZ_BIN, d->op, ew, x, y);
    case IR_NEG:
        if ((x = xw_bc(A, 0, ew)) < 0 || (y = xw_val(A, d->a, ew)) < 0)
            return -1;
        return xw_op2(A, XZ_BIN, IR_SUB, ew, x, y);
    case IR_NOT:
        if ((x = xw_val(A, d->a, ew)) < 0 || (y = xw_bc(A, -1, ew)) < 0)
            return -1;
        return xw_op2(A, XZ_BIN, IR_XOR, ew, x, y);
    case IR_MUL: {
        int ub, sb;
        if (ew == 8)
            return xw_trunc(A, xw_val(A, v, 16), 16, 8);
        if ((x = xw_val(A, d->a, ew)) < 0 || (y = xw_val(A, d->b, ew)) < 0)
            return -1;
        xw_rng(A, d->a, 64, &u, &s), xw_rng(A, d->b, 64, &ub, &sb);
        return xw_op2(A, XZ_BIN, ew == 64 && u <= 32 && ub <= 32 ? XC_UMUL32 : ew == 64 && s <= 32 && sb <= 32 ? XC_SMUL32 : IR_MUL,
                      ew, x, y);
    }
    case IR_SHL:
        if (ir_constv(f, d->b, &c)) {
            c &= d->w - 1;
            if (c >= ew)
                return xw_bc(A, 0, ew);
            if ((x = xw_val(A, d->a, ew)) < 0)
                return -1;
            return xw_shi(A, IR_SHL, ew, x, c);
        }
        m = xw_max(ew, 16);
        goto variable;
    case IR_LSHR: case IR_ASHR:
        if (ir_constv(f, d->b, &c)) {
            o = xw_shpat(A, d, (int)c & (d->w - 1), ew);
            if (o != -2)
                return o;
        }
        xw_rng(A, d->a, d->w == 64 ? 64 : 32, &u, &s);
        if (d->op == IR_ASHR && u < d->w)
            sx = 0;     /* (not negative) */
        else
            sx = d->op == IR_ASHR;
        m = xw_fit(A, d->a, d->w, ew, &sx, sx);
        if (sx && m == 8)
            m = 16;
        if (ir_constv(f, d->b, &c)) {
            c &= d->w - 1;
            if (c >= m && !sx)
                return xw_bc(A, 0, ew);
            if (c >= m)
                c = m - 1;
            if ((x = xw_val(A, d->a, m)) < 0)
                return -1;
            return xw_trunc(A, xw_shi(A, sx ? IR_ASHR : IR_LSHR, m, x, c), m, ew);
        }
        m = xw_max(m, 16);
    variable: {
        /* by a variable count, taken mod w; a count past the lanes' bits
           (they are fewer) shifts everything out in both */
        int k31;
        if ((x = xw_val(A, d->a, m)) < 0 || (y = xw_val(A, d->b, m)) < 0 || (k31 = xw_bc(A, d->w - 1, m)) < 0)
            return -1;
        xw_rng(A, d->b, 64, &u, &s);
        if (u > (d->w == 64 ? 6 : 5) && (y = xw_op2(A, XZ_BIN, IR_AND, m, y, k31)) < 0)
            return -1;
        if (d->op == IR_SHL)
            sx = 0;
        return xw_trunc(A, xw_op2(A, XZ_BIN, d->op == IR_SHL ? XC_SHLV : sx ? XC_SARV : XC_SHRV, m, x, y), m, ew);
    }
    case IR_ROL: case IR_ROR: {
        int cst = ir_constv(f, d->b, &c);
        m = d->w;
        if (m == 16 && cst) {
            c &= 15;
            if ((x = xw_val(A, d->a, 16)) < 0)
                return -1;
            if (c == 8)
                o = (y = xw_kvec(A, XK_BSWAP, 16)) < 0 ? -1 : xw_op2(A, XZ_UN, IR_BSWAP, 16, x, y);
            else {
                int hi = xw_shi(A, IR_SHL, 16, x, d->op == IR_ROL ? c : 16 - c);
                int lo = xw_shi(A, IR_LSHR, 16, x, d->op == IR_ROL ? 16 - c : c);
                o = !c ? x : hi < 0 || lo < 0 ? -1 : xw_op2(A, XZ_BIN, IR_OR, 16, hi, lo);
            }
            return xw_trunc(A, o, 16, ew);
        }
        if (m != 32 && m != 64)
            return xv_vno("a rotation of 8 or 16 bits");
        if ((x = xw_val(A, d->a, m)) < 0)
            return -1;
        if (cst) {
            c &= m - 1;
            o = xw_shi(A, IR_ROL, m, x, d->op == IR_ROL ? c : (m - c) & (m - 1));
        } else
            o = (y = xw_val(A, d->b, m)) < 0 ? -1 : xw_op2(A, XZ_BIN, d->op, m, x, y);
        return xw_trunc(A, o, m, ew);
    }
    case IR_BSWAP:
        if ((x = xw_val(A, d->a, d->w)) < 0 || (y = xw_kvec(A, XK_BSWAP, d->w)) < 0)
            return -1;
        return xw_trunc(A, xw_op2(A, XZ_UN, IR_BSWAP, d->w, x, y), d->w, ew);
    case IR_POPCNT:
        if (d->w != 32 && d->w != 64)
            return xv_vno("a popcnt of 16 bits");
        m = xw_fit(A, d->a, d->w, vec_isa & ISA_AVX512BITALG ? 8 : 32, &sx, 0);
        o = xw_val(A, d->a, m);
        if (o < 0)
            return -1;
        if (vec_isa & (m < 32 ? ISA_AVX512BITALG : ISA_AVX512VPOPCNTDQ))
            o = xw_op2(A, XZ_UN, IR_POPCNT, m, o, -1);
        else {
            /* the bits of each half byte, looked up, added up */
            int lut = xw_kvec(A, XK_POP, m), f4 = xw_bc(A, 0x0f0f0f0f0f0f0f0fll, m), lo, hi, k;
            if (lut < 0 || f4 < 0 || (lo = xw_op2(A, XZ_BIN, IR_AND, m, o, f4)) < 0 || (hi = xw_shi(A, IR_LSHR, m, o, 4)) < 0
                || (hi = xw_op2(A, XZ_BIN, IR_AND, m, hi, f4)) < 0 || (lo = xw_op2(A, XZ_UN, IR_BSWAP, m, lut, lo)) < 0
                || (hi = xw_op2(A, XZ_UN, IR_BSWAP, m, lut, hi)) < 0 || (o = xw_op2(A, XZ_BIN, XC_ADDB, m, lo, hi)) < 0)
                return -1;
            if (m == 64)
                o = (k = xw_bc(A, 0, 64)) < 0 ? -1 : xw_op2(A, XZ_BIN, XC_SADBW, 64, o, k);
            else if ((k = xw_bc(A, 0x01010101, 32)) < 0 || (o = xw_op2(A, XZ_BIN, XC_MADDUBS, 32, o, k)) < 0
                     || (k = xw_bc(A, 0x00010001, 32)) < 0 || (o = xw_op2(A, XZ_BIN, XC_MADDWD, 32, o, k)) < 0)
                return -1;
        }
        return m < ew ? xw_ext(A, o, m, ew, 0) : xw_trunc(A, o, m, ew);
    case IR_LZCNT:
        if ((d->w != 32 && d->w != 64) || !(vec_isa & ISA_AVX512CD))
            return xv_vno("a lzcnt of 16 bits or without AVX512CD");
        if ((x = xw_val(A, d->a, d->w)) < 0)
            return -1;
        return xw_trunc(A, xw_op2(A, XZ_UN, IR_LZCNT, d->w, x, -1), d->w, ew);
    case IR_TZCNT:
        /* w - lzcnt(~a & (a - 1)): w for 0 */
        if ((d->w != 32 && d->w != 64) || !(vec_isa & ISA_AVX512CD))
            return xv_vno("a tzcnt of 16 bits or without AVX512CD");
        if ((x = xw_val(A, d->a, d->w)) < 0 || (y = xw_bc(A, -1, d->w)) < 0
            || (y = xw_op2(A, XZ_BIN, IR_ADD, d->w, x, y)) < 0 || (y = xw_op2(A, XZ_BIN, XC_ANDN, d->w, x, y)) < 0
            || (y = xw_op2(A, XZ_UN, IR_LZCNT, d->w, y, -1)) < 0 || (x = xw_bc(A, d->w, d->w)) < 0)
            return -1;
        return xw_trunc(A, xw_op2(A, XZ_BIN, IR_SUB, d->w, x, y), d->w, ew);
    case IR_SDIV: case IR_SREM: {
        /* by a constant, 32 bits: (x * M >> 31 + l) + (x < 0), M =
           floor(2^(31 + l) / |c|) + 1, l = ceil(log2 |c|): above the
           quotient for |c| a power of two too (-4: ir_divpow2 takes only
           those above 0), else x a multiple of it below 0 gives one more */
        int64_t ac;
        int l, q, t;
        if (d->w != 32 || !ir_constv(f, d->b, &c) || (c = (int32_t)c) == 0 || c == 1 || c == -1 || c == INT32_MIN)
            return xv_vnop("an operation the lanes do not have:", d->op);
        ac = c < 0 ? -c : c;
        for (l = 1; (int64_t)1 << l < ac; l++)
            ;
        /* (M less 2^32 as a signed factor, x added back) */
        if ((x = xw_val(A, d->a, 32)) < 0
            || (q = xw_mulh(A, XC_SMULH, x, (int32_t)(((uint64_t)1 << (31 + l)) / ac + 1))) < 0
            || (q = xw_op2(A, XZ_BIN, IR_ADD, 32, q, x)) < 0 || (q = xw_shi(A, IR_ASHR, 32, q, l - 1)) < 0
            || (t = xw_shi(A, IR_ASHR, 32, x, 31)) < 0
            || (q = c < 0 ? xw_op2(A, XZ_BIN, IR_SUB, 32, t, q) : xw_op2(A, XZ_BIN, IR_SUB, 32, q, t)) < 0)
            return -1;
        if (d->op == IR_SREM && q >= 0) {
            if ((t = xw_bc(A, c, 32)) < 0 || (t = xw_op2(A, XZ_BIN, IR_MUL, 32, q, t)) < 0
                || (x = xw_val(A, d->a, 32)) < 0)
                return -1;
            q = xw_op2(A, XZ_BIN, IR_SUB, 32, x, t);
        }
        return xw_trunc(A, q, 32, ew);
    }
    case IR_SELECT:
        if (d->w < ew) {
            /* (32 bits taken, zero-extended) */
            xw_rng(A, d->b, 64, &u, &s), xw_rng(A, d->c, 64, &m, &s);
            if (u > d->w || m > d->w)
                return xw_ext(A, xw_val(A, v, d->w), d->w, ew, 0);
        }
        {
            /* (a value clamped, compared in wider lanes: clamped in them) */
            IRIns *cd = ir_def(f, ir_res(f, d->a));
            if (cd && !xw_outside(A, cd->dst) && cd->op == IR_ICMP && cd->w == 32 && ew < 32 && ir_constv(f, cd->b, &c)) {
                xw_rng(A, cd->a, 32, &u, &s);
                if (u > ew && s > ew && xw_armof(A, d->b, ir_res(f, cd->a), 0) && xw_armof(A, d->c, ir_res(f, cd->a), 0))
                    return xw_trunc(A, xw_val(A, v, 32), 32, ew);
            }
        }
        if ((x = xw_val(A, d->b, ew)) < 0 || (y = xw_val(A, d->c, ew)) < 0 || (m = xw_mask(A, d->a, 0)) < 0
            || (o = xw_op2(A, XZ_SEL, 0, ew, m, x)) < 0)
            return -1;
        p->op[o].c = y;
        return o;
    case IR_BITCAST:
        if (d->w < ew || (d->w != 32 && d->w != 64))
            return xv_vno("a bitcast read at another width");
        return xw_trunc(A, xw_cls(A, d->a, d->w), d->w, ew);
    case IR_FTOSI: {
        int t = (int)d->imm;
        if ((d->w != 32 && d->w != 64) || (t != 32 && t != 64))
            return xv_vno("a conversion of another width");
        if ((x = xw_fval(A, d->a, d->w)) < 0 || (m = xw_blkmask(A, d)) == -2 || (o = xw_op2(A, XZ_CVT, IR_FTOSI, t, x, -1)) < 0)
            return -1;
        p->op[o].sw = d->w, p->op[o].imm = d->cc == 1, p->op[o].sx = d->cc != 2, p->op[o].k = m, p->op[o].z = 1;
        return t < ew ? xw_ext(A, o, t, ew, 0) : xw_trunc(A, o, t, ew);
    }
    }
    return xv_vnop("an operation the lanes do not have:", d->op);
}

static int xw_val(XWA *A, int v, int ew)
{
    int o, *m;
    v = ir_res(A->f, v);
    if (!v)
        return -1;
    m = &A->map[xw_lg(ew)][v];
    if (*m)
        return *m - 1;
    o = xw_val0(A, v, ew);
    if (o >= 0)
        A->map[xw_lg(ew)][v] = o + 1;
    return o;
}

/* floating value v of w bits (32, 64) in lanes */
static int xw_fval0(XWA *A, int v, int w)
{
    IRFunc *f = A->f;
    XWProg *p = A->p;
    IRIns *d;
    int o, x, y, m, u, s;
    if (f->v[v].t == IRT_I64)
        return xv_vno("an integer read as a floating value");
    if (f->v[v].t != IRT_F64)
        return xv_vno("a value of another class (vector)");
    if (xw_outside(A, v)) {
        if ((x = xw_auxof(A, v, 0, 2)) < 0 || (o = xw_newop(A, XZ_BCAST, w)) < 0)
            return -1;
        p->op[o].arg = x;
        return o;
    }
    d = ir_def(f, v);
    if (!d)
        return xw_join(A, v, w, 1);
    switch (d->op) {
    case IR_LOAD:
        return d->w == w ? xw_loadval(A, d, w) : xv_vno("a load of another width than its lanes");
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FSQRT: case IR_FROUND:
        if (d->w != w)
            return xv_vno("an operation of another width than its lanes");
        if ((x = xw_fval(A, d->a, w)) < 0)
            return -1;
        y = d->op == IR_FSQRT || d->op == IR_FROUND ? -1 : xw_fval(A, d->b, w);
        if ((y < 0 && d->op != IR_FSQRT && d->op != IR_FROUND) || (m = xw_blkmask(A, d)) == -2
            || (o = xw_op2(A, XZ_FBIN, d->op, w, x, y)) < 0)
            return -1;
        p->op[o].k = m, p->op[o].z = 1, p->op[o].imm = d->imm;
        return o;
    case IR_FCVT:
        if ((d->w == 64 ? 32 : 64) != w)
            return xv_vno("a conversion read at another width");
        if ((x = xw_fval(A, d->a, d->w)) < 0 || (m = xw_blkmask(A, d)) == -2 || (o = xw_op2(A, XZ_CVT, IR_FCVT, w, x, -1)) < 0)
            return -1;
        p->op[o].sw = d->w, p->op[o].k = m, p->op[o].z = 1;
        return o;
    case IR_SITOF: {
        int sw = d->w, uns = d->cc == 1;
        if ((d->imm == 64 ? 64 : 32) != w || (sw != 32 && sw != 64))
            return xv_vno("a conversion read at another width");
        /* (a 64-bit integer known to be a 32-bit one: from 32) */
        if (sw == 64) {
            xw_rng(A, d->a, 64, &u, &s);
            if (s <= 32)
                sw = 32, uns = 0;
            else if (u <= 32)
                sw = 32, uns = 1;
        }
        if ((x = xw_val(A, d->a, sw)) < 0 || (o = xw_op2(A, XZ_CVT, IR_SITOF, w, x, -1)) < 0)
            return -1;
        p->op[o].sw = sw, p->op[o].sx = !uns;
        return o;
    }
    case IR_BITCAST:
        if (d->w != w)
            return xv_vno("a bitcast read at another width");
        return xw_cls(A, d->a, w);
    case IR_SELECT: {
        int t, fo, fw, kind;
        if ((kind = xs_fsel(f, d, &t, &fo, &fw)) && fw == w) {
            if ((x = xw_fval(A, t, w)) < 0 || (y = xw_fval(A, fo, w)) < 0)
                return -1;
            return xw_op2(A, XZ_FBIN, kind, w, x, y);
        }
        if ((x = xw_fval(A, d->b, w)) < 0 || (y = xw_fval(A, d->c, w)) < 0 || (m = xw_mask(A, d->a, 0)) < 0
            || (o = xw_op2(A, XZ_SEL, 0, w, m, x)) < 0)
            return -1;
        p->op[o].c = y;
        return o;
    }
    }
    return xv_vnop("an operation the lanes do not have:", d->op);
}

static int xw_fval(XWA *A, int v, int w)
{
    int o;
    v = ir_res(A->f, v);
    if (!v)
        return -1;
    if (A->map[xw_lg(w)][v])
        return A->map[xw_lg(w)][v] - 1;
    o = xw_fval0(A, v, w);
    if (o >= 0)
        A->map[xw_lg(w)][v] = o + 1;
    return o;
}

static int xw_cls(XWA *A, int v, int w)
{
    return A->f->v[ir_res(A->f, v)].t == IRT_F64 ? xw_fval(A, v, w) : xw_val(A, v, w);
}

/* the lanes where value v is not 0 (neg: is 0) as a mask */
static int xw_mask0(XWA *A, int v, int neg)
{
    /* oeq one olt ole ogt oge ueq une ult ule ugt uge ord uno (xv_fcmp) */
    static const unsigned char q[IRF_COUNT] = { 0x00, 0x0c, 0x11, 0x12, 0x1e, 0x1d, 0x08, 0x04, 0x19, 0x1a, 0x16, 0x15,
                                                0x07, 0x03 };
    static const unsigned char sg[IRF_COUNT] = { 0x10, 0x1c, 0x01, 0x02, 0x0e, 0x0d, 0x18, 0x14, 0x09, 0x0a, 0x06, 0x05,
                                                 0x17, 0x13 };
    IRFunc *f = A->f;
    IRIns *d = xw_outside(A, v) ? NULL : ir_def(f, v);
    int o, x, y, m, u, s, ub, sb, sx;
    if (d && d->op == IR_ICMP && (d->w == 32 || d->w == 64)) {
        /* in the narrowest lanes both operands fit: zero-extended, the
           order is the unsigned one whatever the comparison's; sign-
           extended, the comparison's own */
        int cc = neg ? xn_inv[d->cc] : d->cc, uns = cc >= IRC_ULT;
        static const unsigned char imm[IRC_COUNT] = { 0, 4, 1, 2, 6, 5, 1, 2, 6, 5 };
        xw_rng(A, d->a, d->w, &u, &s), xw_rng(A, d->b, d->w, &ub, &sb);
        u = xw_max(u, ub), s = xw_max(s, sb);
        for (m = 8, sx = !uns; m < d->w; m *= 2) {
            if (u <= m) {
                sx = 0;
                break;
            }
            if (s <= m)
                break;
        }
        for (y = m; y <= d->w; y *= 2)
            if (y > m && (xw_has(A, d->a, y) || xw_has(A, d->b, y)) && !xw_has(A, d->a, m) && !xw_has(A, d->b, m)) {
                /* (its operands are there in wider lanes) */
                sx = u <= y && u < d->w ? 0 : !uns;
                m = y;
                break;
            }
        if (m == d->w && u < m)
            sx = 0;
        if ((x = xw_val(A, d->a, m)) < 0 || (y = xw_val(A, d->b, m)) < 0 || (o = xw_op2(A, XZ_CMP, imm[cc], m, x, y)) < 0)
            return -1;
        A->p->op[o].sx = sx, A->p->op[o].mask = 1;
        return o;
    }
    if (d && d->op == IR_FCMP && (d->w == 32 || d->w == 64) && d->cc < IRF_COUNT) {
        int im = d->imm ? sg[d->cc] : q[d->cc];
        if ((x = xw_fval(A, d->a, d->w)) < 0 || (y = xw_fval(A, d->b, d->w)) < 0 || (m = xw_blkmask(A, d)) == -2
            || (o = xw_op2(A, XZ_FCMP, 0, d->w, x, y)) < 0)
            return -1;
        A->p->op[o].imm = neg ? im ^ 4 : im, A->p->op[o].mask = 1, A->p->op[o].k = m;
        return o;
    }
    if (d && (d->op == IR_AND || d->op == IR_OR || d->op == IR_XOR) && ir_bool(f, ir_res(f, d->a), 0)
        && ir_bool(f, ir_res(f, d->b), 0) && !ir_constv(f, d->a, &(int64_t){ 0 }) && !ir_constv(f, d->b, &(int64_t){ 0 })) {
        int op = d->op == IR_XOR ? IR_XOR : (d->op == IR_AND) != neg ? IR_AND : IR_OR;
        if ((x = xw_mask(A, d->a, neg)) < 0 || (y = xw_mask(A, d->b, d->op == IR_XOR ? 0 : neg)) < 0
            || (o = xw_op2(A, XZ_MBIN, op, 0, x, y)) < 0)
            return -1;
        A->p->op[o].mask = 1;
        return o;
    }
    if (d && (d->op == IR_ZEXT || d->op == IR_XOR)) {
        int64_t c;
        if (d->op == IR_ZEXT && ir_bool(f, ir_res(f, d->a), 0))
            return xw_mask(A, d->a, neg);
        if (d->op == IR_XOR && ir_constv(f, d->b, &c) && c == 1 && ir_bool(f, ir_res(f, d->a), 0))
            return xw_mask(A, d->a, !neg);
    }
    if (f->v[v].t != IRT_I64)
        return xv_vno("a condition of another class");
    xw_rng(A, v, 64, &u, &s);
    m = u <= 8 ? 8 : u <= 16 ? 16 : u <= 32 ? 32 : 64;
    if ((x = xw_val(A, v, m)) < 0 || (o = xw_op2(A, XZ_TEST, neg, m, x, x)) < 0)
        return -1;
    A->p->op[o].mask = 1;
    return o;
}

static int xw_mask(XWA *A, int v, int neg)
{
    int o;
    v = ir_res(A->f, v);
    if (!v)
        return -1;
    if (A->mm[neg][v])
        return A->mm[neg][v] - 1;
    o = xw_mask0(A, v, neg);
    if (o >= 0)
        A->mm[neg][v] = o + 1;
    return o;
}

/* whether a load of an if's arm reads what every round reads anyway */
static int xw_safe(XWA *A, XWAcc *ac)
{
    int k;
    if (!A->node[A->in[ac->blk] - 1])
        return 1;
    for (k = 0; k < A->nacc; k++) {
        XWAcc *x = &A->acc[k];
        if (x->ok && !x->st && x->base == ac->base && x->a.coef == ac->a.coef && x->a.disp <= ac->a.disp
            && x->a.disp + x->in->w / 8 >= ac->a.disp + ac->in->w / 8 && !A->node[A->in[x->blk] - 1])
            return 1;
    }
    return 0;
}

/* the load op of access ac, made where the load is (before the stores
   after it), in lanes of its own width */
static int xw_load(XWA *A, XWAcc *ac)
{
    XWProg *p = A->p;
    IRIns *d = ac->in;
    int w = d->w, o, S, m = -1, k;
    XWOp *q;
    if (!ac->ok)
        return xv_vno("load not contiguous (a stride, a gather)");
    S = (int)(ac->a.coef < 0 ? -ac->a.coef : ac->a.coef);
    if (S < w / 8)
        return xv_vno("a load's rounds overlap");
    if (!xw_safe(A, ac) && (m = xw_nodeop(A, A->node[A->in[ac->blk] - 1])) == -2)
        return -1;
    if (S == w / 8) {
        for (k = 0; k < A->nacc; k++)
            if (A->acc[k].op >= 0 && !A->acc[k].st && A->acc[k].base == ac->base && A->acc[k].a.coef == ac->a.coef
                && A->acc[k].a.disp == ac->a.disp && p->op[A->acc[k].op].ew == w && p->op[A->acc[k].op].k == m) {
                /* (the same again, no store since) */
                int j;
                for (j = A->acc[k].op; j < p->nops && p->op[j].kind != XZ_STORE; j++)
                    ;
                if (j == p->nops)
                    return A->acc[k].op;
            }
        if ((o = xw_newop(A, XZ_LOAD, w)) < 0)
            return -1;
        q = &p->op[o];
        q->nw = w, q->disp = (int)ac->a.disp;
    } else {
        /* an element of each S bytes: the S bytes a lane, only those the
           loop reads there read (a mask of bytes), the element shifted
           down. The groups of S bytes begin at the first such element */
        int64_t mn = ac->a.disp, g;
        uint64_t bm = 0;
        if (m >= 0)
            return xv_vno("a load with gaps in an if's arm");
        for (k = 0; k < A->nacc; k++)
            if (A->acc[k].ok && !A->acc[k].st && A->acc[k].base == ac->base && A->acc[k].a.coef == ac->a.coef
                && A->acc[k].in->w < S * 8 && A->acc[k].a.disp < mn && A->acc[k].a.disp > mn - 64)
                mn = A->acc[k].a.disp;
        g = mn + (ac->a.disp - mn) / S * S;
        if (ac->a.disp - g + w / 8 > S)
            return xv_vno("load not contiguous (a stride, a gather)");
        for (k = 0; k < A->nacc; k++)
            if (A->acc[k].ok && !A->acc[k].st && A->acc[k].base == ac->base && A->acc[k].a.coef == ac->a.coef
                && A->acc[k].a.disp >= g && A->acc[k].a.disp + A->acc[k].in->w / 8 <= g + S && xw_safe(A, &A->acc[k]))
                bm |= (((uint64_t)1 << A->acc[k].in->w / 8) - 1) << (A->acc[k].a.disp - g);
        for (o = p->nops - 1; o >= 0 && p->op[o].kind != XZ_STORE; o--)
            if (p->op[o].kind == XZ_LOAD && p->op[o].obj == 1 + ac->base && p->op[o].disp == g && p->op[o].S == S
                && p->op[o].nx == (ac->a.coef < 0) && p->op[o].ew == S * 8)
                break;
        if (o < 0 || p->op[o].kind == XZ_STORE) {
            if ((o = xw_newop(A, XZ_LOAD, S * 8)) < 0)
                return -1;
            q = &p->op[o];
            q->nw = S * 8, q->disp = (int)g, q->obj = 1 + ac->base;
            if (bm != (S == 8 ? 0xff : ((uint64_t)1 << S) - 1))
                q->bm = bm;
            q->S = S, q->nx = ac->a.coef < 0;
            if ((k = xw_basearg(A, ac, &p->op[o].disp)) == -2)
                return -1;
            p->op[o].arg = k;
        }
        ac->op = o, ac->sh = (int)(ac->a.disp - g) * 8;
        return o;
    }
    q->k = m, q->z = 1;
    q->S = S, q->nx = ac->a.coef < 0;
    if ((k = xw_basearg(A, ac, &p->op[o].disp)) == -2)
        return -1;
    p->op[o].arg = k;
    ac->op = o;
    return o;
}

/* load d's value in lanes of ew bits (zero-extended) */
static int xw_loadval(XWA *A, IRIns *d, int ew)
{
    XWAcc *ac = xw_accof(A, d);
    int o, m, k;
    if (!ac || ac->op < 0)
        return xv_vno(ac && ac->why ? ac->why : "load not contiguous (a stride, a gather)");
    o = ac->op, m = A->p->op[o].ew;
    if (m > d->w) {
        /* (one of a lane's elements) */
        o = xw_shi(A, IR_LSHR, m, o, ac->sh);
        if (ew > d->w && ac->sh + d->w < m) {
            if ((k = xw_bc(A, d->w == 32 ? 0xffffffffLL : (1 << d->w) - 1, m)) < 0)
                return -1;
            o = xw_op2(A, XZ_BIN, IR_AND, m, o, k);
        }
    }
    return m < ew ? xw_ext(A, o, m, ew, 0) : xw_trunc(A, o, m, ew);
}

static int xw_store(XWA *A, XWAcc *ac)
{
    XWProg *p = A->p;
    IRIns *d = ac->in;
    int o, x, m, k, S = (int)(ac->a.coef < 0 ? -ac->a.coef : ac->a.coef);
    if (ac->ok && ac->a.cp) {
        /* the lanes that run, side by side (vpcompress; bytes and words in
           lanes of 32 bits without VBMI2) */
        int ew = d->w < 32 && !(vec_isa & ISA_AVX512VBMI2) ? 32 : d->w;
        if ((m = xw_nodeop(A, A->node[A->in[ac->blk] - 1])) < 0
            || (x = ew == d->w ? xw_cls(A, d->a, ew) : xw_val(A, d->a, ew)) < 0 || (o = xw_op2(A, XZ_STORE, 0, ew, x, -1)) < 0)
            return -1;
        for (k = 0; A->cp[k].prm != ac->a.cp; k++)
            ;
        p->op[o].k = m, p->op[o].nw = d->w, p->op[o].cr = k + 1, p->op[o].S = (int)ac->a.ccf, p->op[o].disp = (int)ac->a.disp;
        ac->op = o;
        if (A->base[ac->base].n || A->base[ac->base].fp) {
            if (A->base[ac->base].fp && !A->base[ac->base].n)
                k = xw_auxof(A, 0, 1 + 100 + (int)(ac - A->acc), 1), p->op[o].disp = 0;
            else if ((k = xw_basearg(A, ac, &p->op[o].disp)) == -2)
                k = -1;
            if (k < 0)
                return -1;
            p->op[o].arg = k;
        }
        return o;
    }
    if (!ac->ok || S != d->w / 8)
        return xv_vno("store not contiguous (a stride, a scatter)");
    if ((m = xw_nodeop(A, A->node[A->in[ac->blk] - 1])) == -2)
        return -1;
    if ((x = xw_cls(A, d->a, d->w)) < 0 || (o = xw_op2(A, XZ_STORE, 0, d->w, x, -1)) < 0)
        return -1;
    p->op[o].k = m, p->op[o].nw = d->w, p->op[o].S = S, p->op[o].nx = ac->a.coef < 0, p->op[o].disp = (int)ac->a.disp;
    if ((k = xw_basearg(A, ac, &p->op[o].disp)) == -2)
        return -1;
    p->op[o].arg = k;
    ac->op = o;
    return o;
}

/* ---- reductions ---- */

/* value v in lanes of ew bits, made only of ops no wider; -1 (and
   nothing made): not so */
static int xw_try(XWA *A, int v, int ew)
{
    XWProg *p = A->p;
    int n0 = p->nops, a0 = p->naux, o, k, j, ok;
    const char *w0 = xv_vwhy;
    o = xw_val(A, v, ew);
    ok = o >= 0;
    for (k = n0; k < p->nops && ok; k++)
        if (p->op[k].ew > ew || p->op[k].sw > xw_max(ew, 16))
            ok = 0;
    if (ok)
        return o;
    xv_vwhy = w0;
    p->nops = n0, p->naux = a0;
    for (j = 0; j < 6; j++) {
        int *m = j < 4 ? A->map[j] : A->mm[j - 4];
        for (k = 1; k < A->f->nvals; k++)
            if (m[k] > n0)
                m[k] = 0;
    }
    for (k = 1; k < A->nn; k++)
        if (A->nd[k].op >= n0)
            A->nd[k].op = -2;
    return -1;
}

/* v = |a - b| of two values of 8 bits (zero-extended): a > b ? a - b : b
   - a, or d = a - b, d < 0 ? -d : d */
static int xw_absdiff(XWA *A, int v, int *pa, int *pb)
{
    IRFunc *f = A->f;
    IRIns *d = ir_def(f, ir_res(f, v)), *c, *x, *y;
    int t, e, a, b, u, s, cc;
    int64_t z;
    if (!d || d->op != IR_SELECT || !(c = ir_def(f, ir_res(f, d->a))) || c->op != IR_ICMP || c->w != 32)
        return 0;
    t = ir_res(f, d->b), e = ir_res(f, d->c), cc = c->cc;
    if (cc == IRC_SLT || cc == IRC_SLE || cc == IRC_ULT || cc == IRC_ULE)
        a = t, t = e, e = a;        /* (t where the first is the larger) */
    else if (cc != IRC_SGT && cc != IRC_SGE && cc != IRC_UGT && cc != IRC_UGE)
        return 0;
    if (!(x = ir_def(f, t)) || !(y = ir_def(f, e)) || x->op != IR_SUB || x->w != 32)
        return 0;
    if (ir_constv(f, c->b, &z) && z == 0 && ir_res(f, c->a) == t && cc < IRC_ULT) {
        if (!((y->op == IR_NEG && ir_res(f, y->a) == t) || (y->op == IR_SUB && ir_constv(f, y->a, &z) && !z && ir_res(f, y->b) == t))
            || y->w != 32)
            return 0;
        a = ir_res(f, x->a), b = ir_res(f, x->b);
    } else {
        a = ir_res(f, c->a), b = ir_res(f, c->b);
        if (y->op != IR_SUB || y->w != 32 || ir_res(f, x->a) != a || ir_res(f, x->b) != b || ir_res(f, y->a) != b
            || ir_res(f, y->b) != a)
            return 0;
    }
    xw_rng(A, a, 32, &u, &s);
    if (u > 8)
        return 0;
    xw_rng(A, b, 32, &u, &s);
    if (u > 8)
        return 0;
    *pa = a, *pb = b;
    return 1;
}

typedef struct XWChain { int v, m, sub; } XWChain;

/* the terms of a reduction's chain from v (used in the lanes m) back to
   the parameter; how many, -1: no */
static int xw_terms(XWA *A, int prm, const char *ch, int v, int m, XWChain *t, int n)
{
    IRFunc *f = A->f;
    IRIns *d;
    int x, q, e, k;
    v = ir_res(f, v);
    if (v == prm)
        return n;
    if (n < 0 || n > 4)
        return -1;
    d = ir_def(f, v);
    if (!d) {
        /* joined: each way's value in the way's lanes */
        int bi = f->v[v].block;
        IRBlock *B = &f->b[bi];
        for (k = 0; k < B->nparam && B->param[k] != v; k++)
            ;
        for (q = 0; q < B->npred; q++) {
            int pb = B->pred[q];
            for (e = 0; e < q && B->pred[e] != pb; e++)
                ;
            if (e < q)
                continue;
            for (e = 0; e < (f->b[pb].term == IRT_CBR ? 2 : 1); e++) {
                int en, r;
                if (f->b[pb].succ[e].to != bi || ir_res(f, f->b[pb].succ[e].args[k]) == prm)
                    continue;
                if ((en = xw_nodeop(A, xw_edge(A, pb, e))) == -2)
                    return -1;
                r = en < 0 ? m : m < 0 ? en : xw_op2(A, XZ_MBIN, IR_AND, 0, m, en);
                if (r >= 0)
                    A->p->op[r].mask = 1;
                if (r < 0 && (m >= 0 || en >= 0))
                    return -1;
                if ((n = xw_terms(A, prm, ch, f->b[pb].succ[e].args[k], r, t, n)) < 0)
                    return -1;
            }
        }
        return n;
    }
    switch (d->op) {
    case IR_ZEXT: case IR_SEXT:
        return xw_terms(A, prm, ch, d->a, m, t, n);
    case IR_SELECT:
        for (q = 0; q < 2; q++) {
            int r, s = ir_res(f, q ? d->c : d->b);
            if (s == prm)
                continue;
            if ((r = xw_mask(A, d->a, q)) < 0 || (m >= 0 && (r = xw_op2(A, XZ_MBIN, IR_AND, 0, m, r)) < 0))
                return -1;
            A->p->op[r].mask = 1;
            if ((n = xw_terms(A, prm, ch, s, r, t, n)) < 0)
                return -1;
        }
        return n;
    }
    x = ch[ir_res(f, d->a)] ? 0 : 1;
    if (n == 4)
        return -1;
    t[n].v = ir_res(f, x ? d->a : d->b), t[n].m = m, t[n].sub = d->op == IR_SUB;
    return xw_terms(A, prm, ch, x ? d->b : d->a, m, t, n + 1);
}

/* the mask x & m */
static int xw_and(XWA *A, int x, int m)
{
    int o;
    if (x < 0 || m < 0)
        return x;
    if ((o = xw_op2(A, XZ_MBIN, IR_AND, 0, m, x)) >= 0)
        A->p->op[o].mask = 1;
    return o;
}

/* header parameter prm, its next value arg, start its first: a reduction
   (its accumulator changed by + - * & | ^ alone, in some lanes or all) */
static int xw_redn(XWA *A, int prm, int arg, int start, const int *uses, int fp)
{
    IRFunc *f = A->f;
    XWProg *p = A->p;
    XWRed *R = &p->red[p->nred];
    XWChain t[5];
    char *ch = pecc_mallocz(f->nvals);
    int q, j, k, e, op = 0, w = 0, nar = 0, n, swap = 0, u, s, r = 0;
    int64_t c;
#define XW_CH(x) ((x) && ch[ir_res(f, x)])
#define XW_FAIL(s) do { xv_no(s); goto out; } while (0)
    ch[prm] = 1;
    for (q = 0; q < A->nb; q++) {
        IRBlock *B = &f->b[A->blk[q]];
        for (k = 0; k < B->nparam; k++) {
            int in = 0, no = 0;
            for (j = 0; j < B->npred; j++)
                for (e = 0; e < (f->b[B->pred[j]].term == IRT_CBR ? 2 : 1); e++)
                    if (f->b[B->pred[j]].succ[e].to == A->blk[q]) {
                        if (XW_CH(f->b[B->pred[j]].succ[e].args[k]))
                            in = 1;
                        else
                            no = 1;
                    }
            if (in && no)
                XW_FAIL("a reduction's value joined with another");
            ch[B->param[k]] = in;
        }
        for (j = 0; j < B->nins; j++) {
            IRIns *d = &B->ins[j];
            int a = XW_CH(d->a), b = XW_CH(d->b), cc = XW_CH(d->c), o = d->op == IR_SUB ? IR_ADD : d->op;
            if (d->op == IR_NOP)
                continue;
            if ((d->m.kind == IRA_VAL && XW_CH(d->m.base)) || XW_CH(d->m.index))
                XW_FAIL("a header parameter an address goes by (an induction)");
            if (!a && !b && !cc)
                continue;
            if (d->op == IR_SELECT ? a || !b || !cc : d->op == IR_ZEXT || d->op == IR_SEXT ? 0 : cc || (a && b))
                XW_FAIL("a reduction's value read elsewhere in the loop (a running value, a scan)");
            switch (d->op) {
            case IR_SELECT:
                break;
            case IR_ZEXT: case IR_SEXT:
                if (d->w == 8 || d->w == 16)
                    nar = nar && nar < d->w ? nar : d->w;
                else if (d->w != 32 || d->op == IR_SEXT)
                    XW_FAIL("a reduction's value extended in the loop");
                break;
            case IR_SUB:
                if (b)
                    XW_FAIL("a reduction subtracted from");
                /* fall through */
            case IR_ADD: case IR_XOR: case IR_OR: case IR_AND: case IR_MUL: case IR_FADD: case IR_FMUL:
                if ((op && op != o) || (w && w != d->w) || (d->w != 32 && d->w != 64))
                    XW_FAIL("a reduction of more than one operation");
                op = o, w = d->w, swap = b;
                break;
            default:
                snprintf(xv_vbuf, sizeof xv_vbuf, "a header parameter not a sum, product, and, or, xor: %s", ir_opname[d->op]);
                XW_FAIL(xv_vbuf);
            }
            if (d->dst) {
                ch[d->dst] = 1;
                if (uses[d->dst] > 1)
                    XW_FAIL("a reduction's value read elsewhere in the loop (a running value, a scan)");
            }
        }
        if (B->term == IRT_CBR && XW_CH(B->cond))
            XW_FAIL("a reduction's value decides a branch");
    }
    if (!ch[ir_res(f, arg)] || !op)
        XW_FAIL("a header parameter carried on as it is or from another one (a recurrence)");
    memset(R, 0, sizeof *R);
    R->op = op, R->ew = R->rw = w, R->div = 1, R->fl = op == IR_FADD || op == IR_FMUL;
    if (R->fl && f->v[prm].t != IRT_F64)
        XW_FAIL("a floating reduction of another class");
    if (R->fl && !fp && op == IR_FMUL)
        XW_FAIL("a floating product in the source's order");
    if (nar) {
        /* only the low bits kept: what reads the result reads only them,
           or it has no others */
        int low = 1;
        if (op == IR_MUL && nar == 8)
            XW_FAIL("a product of 8 bits");
        for (k = 0; k < f->nblocks && low; k++) {
            IRBlock *B = &f->b[k];
            if (k == A->h || A->in[k])
                continue;
            for (j = 0; j < B->nins; j++) {
                IRIns *d = &B->ins[j];
                if (d->op == IR_NOP)
                    continue;
                if (ir_res(f, d->a) == prm && !((d->op == IR_ZEXT || d->op == IR_SEXT || (d->op == IR_STORE)) && d->w <= nar))
                    low = 0;
                if (ir_res(f, d->b) == prm || ir_res(f, d->c) == prm || (d->m.kind == IRA_VAL && ir_res(f, d->m.base) == prm)
                    || ir_res(f, d->m.index) == prm)
                    low = 0;
                for (e = 0; e < d->naux; e++)
                    if (ir_res(f, d->aux[e]) == prm)
                        low = 0;
            }
            if (B->term == IRT_CBR && ir_res(f, B->cond) == prm)
                low = 0;
            for (j = 0; j < B->nret; j++)
                if (ir_res(f, B->ret[j]) == prm)
                    low = 0;
        }
        for (k = 0; k < f->nblocks && low; k++)
            for (e = 0; e < (f->b[k].term == IRT_CBR ? 2 : f->b[k].term == IRT_BR ? 1 : 0); e++)
                for (j = 0; j < f->b[k].succ[e].nargs; j++)
                    if (!A->in[k] && ir_res(f, f->b[k].succ[e].args[j]) == prm)
                        low = 0;
        if (!low) {
            xw_rng(A, arg, 64, &u, &s);
            if (u > nar || A->zb[ir_res(f, start)] > nar)
                XW_FAIL("a reduction of 8 or 16 bits whose upper bits are read");
        }
        R->ew = nar;
    }
    xv_vwhy = NULL;
    if ((n = xw_terms(A, prm, ch, arg, -1, t, 0)) <= 0) {
        xv_nov("a reduction's terms not in lanes");
        goto out;
    }
    R->nt = n;
    for (k = 0; k < n; k++)
        R->t[k].m = t[k].m, R->t[k].sub = t[k].sub, R->t[k].y = -1;
    if (R->fl && !fp) {
        /* (in the source's order: the lanes added to the sum one by one) */
        if (n > 1)
            XW_FAIL("a floating sum of several terms in the source's order");
        R->kind = XR_ORD, R->swap = swap;
    }
    if (op == IR_ADD && !nar) {
        int ok, ew = 64;
        /* a count: the masks' bits counted, where the lanes compared are
           narrower than the sum's */
        for (k = 0, ok = 1; k < n && ok; k++)
            ok = ir_bool(f, t[k].v, 0) && (!ir_constv(f, t[k].v, &c) || (c == 1 && t[k].m >= 0));
        if (ok) {
            for (k = 0; k < n; k++) {
                int m = ir_constv(f, t[k].v, &c) ? t[k].m : xw_and(A, xw_mask(A, t[k].v, 0), t[k].m), o;
                if (m < 0) {
                    xv_nov("a reduction's operand not in lanes");
                    goto out;
                }
                R->t[k].m = m;
                for (o = m; p->op[o].kind == XZ_MBIN; o = p->op[o].b)
                    ;
                ew = xw_min(ew, p->op[o].ew);
            }
            if (ew <= 16 || ew < w)
                R->kind = XR_CNT;
            else if ((j = xw_bc(A, 1, w)) < 0)
                goto out;
            else
                for (k = 0; k < n; k++)
                    R->t[k].x = j;
            r = 1;
            goto out;
        }
        /* sums of bytes, of differences of bytes: vpsadbw */
        for (k = 0, ok = 1; k < n && ok; k++) {
            int a, b;
            if (xw_absdiff(A, t[k].v, &a, &b))
                ok = (R->t[k].x = xw_try(A, a, 8)) >= 0 && (R->t[k].y = xw_try(A, b, 8)) >= 0;
            else {
                xw_rng(A, t[k].v, 64, &u, &s);
                ok = u <= 8 && (R->t[k].x = xw_try(A, t[k].v, 8)) >= 0 && (R->t[k].y = xw_bc(A, 0, 8)) >= 0;
            }
        }
        if (ok) {
            R->kind = XR_SAD, R->div = 8, R->ew = 64;
            r = 1;
            goto out;
        }
        /* products of bytes (VNNI's vpdpbusd), of words (vpmaddwd) */
        for (e = vec_isa & ISA_AVX512VNNI ? 0 : 1; e < 2 && w == 32; e++) {
            for (k = 0, ok = 1; k < n && ok; k++) {
                IRIns *d = ir_def(f, t[k].v);
                int a = t[k].v, b = 0, ub, sb;
                if (d && !xw_outside(A, t[k].v) && d->op == IR_MUL && d->w == 32)
                    a = ir_res(f, d->a), b = ir_res(f, d->b);
                xw_rng(A, a, 32, &u, &s);
                if (b)
                    xw_rng(A, b, 32, &ub, &sb);
                else
                    ub = 1, sb = 2;
                if (e) {
                    ok = s <= 16 && sb <= 16 && (R->t[k].x = xw_try(A, a, 16)) >= 0
                        && (R->t[k].y = b ? xw_try(A, b, 16) : xw_bc(A, 1, 16)) >= 0;
                    continue;
                }
                if (!(ub <= 8 && s <= 8)) {
                    int x = a;
                    a = b, b = x;       /* (x: the unsigned one) */
                    x = ub, ub = u, u = x;
                    x = sb, sb = s, s = x;
                }
                ok = !t[k].sub && ub <= 8 && s <= 8
                    && (R->t[k].x = b ? xw_try(A, b, 8) : xw_bc(A, 1, 8)) >= 0
                    && (R->t[k].y = a ? xw_try(A, a, 8) : xw_bc(A, 1, 8)) >= 0;
            }
            if (ok) {
                R->kind = e ? XR_MADD : XR_DPB, R->div = e ? 2 : 4;
                r = 1;
                goto out;
            }
        }
        for (k = 0; k < n; k++)
            R->t[k].y = -1;
    }
    for (k = 0; k < n; k++) {
        xv_vwhy = NULL;
        if ((R->t[k].x = R->fl ? xw_fval(A, t[k].v, w) : xw_val(A, t[k].v, R->ew)) < 0) {
            xv_nov("a reduction's operand not in lanes");
            goto out;
        }
    }
    r = 1;
out:
    pecc_free(ch);
    return r;
#undef XW_CH
#undef XW_FAIL
}

/* ---- the ops made fewer ---- */

/* op o's operands: how many (o->a, b, c, k where not -1) */
static int xw_opnd(XWOp *o, int **q)
{
    int n = 0;
    if (o->a >= 0)
        q[n++] = &o->a;
    if (o->b >= 0)
        q[n++] = &o->b;
    if (o->c >= 0)
        q[n++] = &o->c;
    if (o->k >= 0)
        q[n++] = &o->k;
    return n;
}

static void xw_uses(XWProg *p, int *u)
{
    int k, j, n, *q[4];
    memset(u, 0, p->nops * sizeof *u);
    for (k = 0; k < p->nred; k++)
        for (j = 0; j < p->red[k].nt; j++) {
            XWRed *R = &p->red[k];
            if (R->kind != XR_CNT)
                u[R->t[j].x]++;
            if (R->t[j].y >= 0)
                u[R->t[j].y]++;
            if (R->t[j].m >= 0)
                u[R->t[j].m]++;
        }
    for (k = p->nops - 1; k >= 0; k--) {
        /* (an op's operands come before it) */
        if (p->op[k].kind == XZ_NONE)
            continue;
        if (!u[k] && p->op[k].kind != XZ_STORE && !(p->op[k].kind == XZ_KVEC && p->op[k].inv)) {
            p->op[k].kind = XZ_NONE;
            continue;
        }
        for (n = xw_opnd(&p->op[k], q), j = 0; j < n; j++)
            u[*q[j]]++;
    }
}

static int xw_isbc(XWProg *p, int o, int64_t c)
{
    return o >= 0 && p->op[o].kind == XZ_BCAST && p->op[o].arg < 0 && p->op[o].imm == c;
}

static int xw_logic(XWOp *o)
{
    return o->kind == XZ_BIN && (o->op == IR_AND || o->op == IR_OR || o->op == IR_XOR || o->op == XC_ANDN) && o->k < 0;
}

static int xw_ltab(int op, int a, int b)
{
    return (op == IR_AND ? a & b : op == IR_OR ? a | b : op == IR_XOR ? a ^ b : ~a & b) & 0xff;
}

static void xw_combine(XWProg *p)
{
    int *u = pecc_malloc(XW_MAXOPS * sizeof *u), k, pass;
    for (pass = 0; pass < 3; pass++) {
        xw_uses(p, u);
        for (k = 0; k < p->nops; k++) {
            XWOp *o = &p->op[k], *a = o->a >= 0 ? &p->op[o->a] : NULL, *b = o->b >= 0 ? &p->op[o->b] : NULL;
            XWOp *c = o->c >= 0 ? &p->op[o->c] : NULL;
            if (o->kind == XZ_EXT && a->kind == XZ_LOAD && !a->bm && a->nw == a->ew && u[o->a] == 1) {
                /* a load widened as it is loaded: at the load's place (a
                   store may be between) */
                int l = o->a;
                a->ew = o->ew, a->sx = o->sx;
                o->kind = XZ_NONE;
                for (l = k + 1; l < p->nops; l++) {
                    int *q[4], n = xw_opnd(&p->op[l], q), j;
                    for (j = 0; j < n && p->op[l].kind; j++)
                        if (*q[j] == k)
                            *q[j] = o->a, u[o->a]++, u[k]--;
                }
                for (l = 0; l < p->nred; l++) {
                    int j;
                    for (j = 0; j < p->red[l].nt; j++) {
                        if (p->red[l].kind != XR_CNT && p->red[l].t[j].x == k)
                            p->red[l].t[j].x = o->a;
                        if (p->red[l].t[j].y == k)
                            p->red[l].t[j].y = o->a;
                    }
                }
                continue;
            }
            if (o->kind == XZ_SEL && a->kind == XZ_CMP && o->a >= 0) {
                /* the comparison's operands: a minimum or maximum; |x|;
                   the difference or 0 */
                int lt = a->op == 1 || a->op == 2, gt = a->op == 5 || a->op == 6, sat = o->ew <= 16;
                int same = o->b == a->a && o->c == a->b, opp = o->b == a->b && o->c == a->a;
                if (a->ew == o->ew && a->k < 0 && (lt || gt) && (same || opp)) {
                    int mn = lt == same;
                    int sg = a->sx, x = a->a, y = a->b;
                    o->kind = XZ_BIN, o->op = mn ? (sg ? XB_MINS : XB_MINU) : sg ? XB_MAXS : XB_MAXU;
                    o->a = x, o->b = y, o->c = -1;
                    continue;
                }
                if (a->ew == o->ew && a->k < 0 && a->sx && (lt || gt) && p->op[a->b].kind == XZ_BCAST && p->op[a->b].arg < 0) {
                    /* x < K ? K : min(x, C), K <= C: the maximum of K and
                       the minimum; so the other ways round */
                    int s;
                    for (s = 0; s < 2; s++) {
                        int kk = s ? o->c : o->b, in = s ? o->b : o->c, mx = (s == 0) == lt;
                        XWOp *q = &p->op[in];
                        if (kk == a->b && q->kind == XZ_BIN && q->a == a->a && q->k < 0 && q->op == (mx ? XB_MINS : XB_MAXS)
                            && p->op[q->b].kind == XZ_BCAST && p->op[q->b].arg < 0
                            && (mx ? p->op[kk].imm <= p->op[q->b].imm : p->op[kk].imm >= p->op[q->b].imm)) {
                            o->kind = XZ_BIN, o->op = mx ? XB_MAXS : XB_MINS;
                            o->a = in, o->b = kk, o->c = -1;
                            break;
                        }
                    }
                    if (s < 2)
                        continue;
                }
                if (a->ew == o->ew && a->k < 0 && a->sx && (lt || gt) && xw_isbc(p, a->b, 0)) {
                    int neg = lt ? o->b : o->c, pos = lt ? o->c : o->b;
                    if (pos == a->a && p->op[neg].kind == XZ_BIN && p->op[neg].op == IR_SUB && xw_isbc(p, p->op[neg].a, 0)
                        && p->op[neg].b == pos) {
                        o->kind = XZ_UN, o->op = XC_ABS, o->a = pos, o->b = o->c = -1;
                        continue;
                    }
                }
                if (a->ew == o->ew && a->k < 0 && !a->sx && sat && (lt || gt)) {
                    int d = xw_isbc(p, o->c, 0) ? o->b : xw_isbc(p, o->b, 0) ? o->c : -1;
                    if (d >= 0) {
                        int g = d == o->b ? gt : lt, hi = g ? a->a : a->b, lo = g ? a->b : a->a;
                        if (p->op[d].kind == XZ_BIN && p->op[d].op == IR_SUB && p->op[d].a == hi && p->op[d].b == lo) {
                            o->kind = XZ_BIN, o->op = XB_SUBUS, o->a = hi, o->b = lo, o->c = -1;
                            continue;
                        }
                    }
                }
            }
            if (o->kind == XZ_SEL && xw_isbc(p, o->c, 0) && b && u[o->b] == 1 && b->k < 0
                && (b->kind == XZ_BIN || b->kind == XZ_UN || b->kind == XZ_TERN || b->kind == XZ_FBIN)
                && !(b->ew < 32 && (b->kind == XZ_TERN || xw_logic(b))) && !(b->kind == XZ_UN && b->op == IR_BSWAP)
                && !(b->kind == XZ_BIN && b->op >= XC_UMULH)) {
                /* m ? x : 0: x made in m's lanes alone */
                int m = o->a;
                *o = *b;
                o->k = m, o->z = 1;
                b->kind = XZ_NONE;
                continue;
            }
            if (o->kind == XZ_TEST && u[o->a] == 1 && a->kind == XZ_BIN && a->op == IR_AND && a->k < 0 && o->a == o->b) {
                o->a = a->a, o->b = a->b;
                a->kind = XZ_NONE;
                continue;
            }
            if (o->kind == XZ_MBIN && o->op == IR_AND && (u[o->b] == 1 || u[o->a] == 1)) {
                /* a comparison done in the other mask's lanes */
                int s;
                for (s = 0; s < 2; s++) {
                    int x = s ? o->a : o->b, m = s ? o->b : o->a;
                    XWOp *q = &p->op[x];
                    if (u[x] == 1 && x > m && q->k < 0 && (q->kind == XZ_CMP || q->kind == XZ_FCMP || q->kind == XZ_TEST)) {
                        *o = *q;
                        o->k = m;
                        q->kind = XZ_NONE;
                        break;
                    }
                }
                if (s < 2)
                    continue;
            }
            if (pass && xw_logic(o)) {
                /* two or three logic operations of three values: vpternlog */
                int s;
                for (s = 1; s >= 0; s--) {
                    int x = s ? o->b : o->a, y = s ? o->a : o->b;
                    XWOp *q = &p->op[x];
                    if (u[x] != 1 || !(xw_logic(q) || (q->kind == XZ_TERN && q->k < 0)) || q->ew != o->ew)
                        continue;
                    if (q->kind == XZ_TERN) {
                        int in = y == q->a ? 0xf0 : y == q->b ? 0xcc : y == q->c ? 0xaa : -1;
                        if (in < 0)
                            continue;
                        o->imm = s ? xw_ltab(o->op, in, (int)q->imm) : xw_ltab(o->op, (int)q->imm, in);
                        o->a = q->a, o->b = q->b, o->c = q->c;
                    } else {
                        int t = xw_ltab(q->op, 0xf0, 0xcc);
                        int in = y == q->a ? 0xf0 : y == q->b ? 0xcc : 0xaa;
                        XWOp *w = &p->op[y];
                        if (in == 0xaa && xw_logic(w) && u[y] == 1 && w->ew == o->ew
                            && (w->a == q->a || w->a == q->b || w->b == q->a || w->b == q->b)) {
                            /* (both sides logic, three values in all) */
                            int z = w->a == q->a || w->a == q->b ? w->b : w->a;
                            int ia = w->a == q->a ? 0xf0 : w->a == q->b ? 0xcc : 0xaa;
                            int ib = w->b == q->a ? 0xf0 : w->b == q->b ? 0xcc : 0xaa;
                            int tw = xw_ltab(w->op, ia, ib);
                            o->imm = s ? xw_ltab(o->op, tw, t) : xw_ltab(o->op, t, tw);
                            o->a = q->a, o->b = q->b, o->c = z;
                            w->kind = XZ_NONE;
                        } else {
                            o->imm = s ? xw_ltab(o->op, in, t) : xw_ltab(o->op, t, in);
                            o->a = q->a, o->b = q->b, o->c = in == 0xaa ? y : q->a;
                        }
                    }
                    o->kind = XZ_TERN;
                    q->kind = XZ_NONE;
                    break;
                }
            }
            (void)c;
        }
    }
    xw_uses(p, u);
    pecc_free(u);
}

/* loads read by one op alone, right as its last operand: read by the
   instruction itself (after xw_combine; minew: no access of an op's lanes
   of fewer bits, L of them, is a whole vector) */
static void xw_folds(XWProg *p, int minew)
{
    int *u = pecc_malloc(XW_MAXOPS * sizeof *u), k, j, q;
    xw_uses(p, u);
    for (k = 0; k < p->nops + p->nred; k++) {
        XWOp *o = k < p->nops ? &p->op[k] : NULL;
        XWRed *R = o ? NULL : &p->red[k - p->nops];
        int *x = NULL, *y = NULL, ew, km, sw = 0;
        if (o) {
            ew = o->ew, km = o->k;
            if (o->kind == XZ_BIN) {
                x = &o->b;
                if (o->op == IR_ADD || o->op == IR_MUL || o->op == IR_AND || o->op == IR_OR || o->op == IR_XOR
                    || (o->op >= XB_MINS && o->op <= XB_MAXU) || o->op == XC_AVG)
                    y = &o->a;
                if (xw_logic(o) && ew < 32)
                    continue;
                if (o->op == XC_UMULH || o->op == XC_SMULH || (o->op >= XC_ADDB && o->op <= XC_MADDWD))
                    continue;
            } else if (o->kind == XZ_FBIN)
                x = o->op == IR_FSQRT || o->op == IR_FROUND ? &o->a : &o->b;
            else if (o->kind == XZ_CMP || o->kind == XZ_FCMP || o->kind == XZ_TEST)
                x = &o->b;
            else if (o->kind == XZ_CVT && o->ew >= o->sw && p->U == 1)
                x = &o->a, sw = o->sw;
            else if (o->kind == XZ_UN && o->op != IR_BSWAP)
                x = &o->a;
            else if (o->kind == XZ_SHI && ew > 8)
                x = &o->a;
            if (sw)
                ew = sw;
        } else {
            if ((R->kind != XR_BIN && R->kind != XR_MM) || R->rmm >= 2 || R->nt != 1 || p->U > 1)
                continue;
            x = &R->t[0].x, ew = R->ew, km = R->t[0].m;
            if (ew < 32 && (R->op == IR_AND || R->op == IR_OR || R->op == IR_XOR))
                continue;
        }
        if (!x || ew < minew)
            continue;
        for (q = 0; q < 2; q++, x = y) {
            XWOp *l;
            if (!x || *x < 0)
                break;
            l = &p->op[*x];
            if (l->kind != XZ_LOAD || l->fold || l->bm || l->neg || l->nw != l->ew || l->ew != ew || u[*x] != 1 || (l->k >= 0 && l->k != km))
                continue;
            for (j = *x + 1; j < k && j < p->nops && p->op[j].kind != XZ_STORE; j++)
                ;
            if (j < k && j < p->nops)
                continue;
            l->fold = 1;
            if (q) {
                j = o->a, o->a = o->b, o->b = j;
            }
            break;
        }
    }
    pecc_free(u);
}

/* ---- the lowering ---- */

/* a constant of n bytes (1 to 64) in .rodata, each once a function */
static struct xw_cst { unsigned char b[64]; int n; Sym *sym; } *xw_csts;
static int xw_ncst, xw_acst;

static Sym *xw_cst(const void *b, int n)
{
    int c;
    for (c = 0; c < xw_ncst; c++)
        if (xw_csts[c].n == n && !memcmp(xw_csts[c].b, b, n))
            return xw_csts[c].sym;
    {
        size_t off = section_add(rodata_section, n, n);
        CType t;
        memset(&t, 0, sizeof t);
        t.t = VT_BYTE;
        memcpy(rodata_section->data + off, b, n);
        IR_GROW(xw_csts, xw_ncst, xw_acst);
        memcpy(xw_csts[c].b, b, n);
        xw_csts[c].n = n;
        xw_csts[c].sym = get_sym_ref(&t, rodata_section, off, n);
        xw_ncst++;
    }
    return xw_csts[c].sym;
}

static int xw_ll(int bits) { return bits > 256 ? 2 : bits > 128 ? 1 : 0; }

/* op reg{k}{z}, vvvv, rm: registers */
static void xe(int ll, int pp, int map, int W, int opc, int reg, int vvvv, int rm, int k, int z)
{
    EvexDeco d = { k > 0 ? k : 0, k > 0 && z, 0 };
    evex_rr(ll, pp, map, W, opc, reg, vvvv, rm, &d);
}

/* op reg{k}{z}, [base + idx * S + disp], n bytes there */
static void xm(int ll, int pp, int map, int W, int opc, int reg, int base, int idx, int S, int disp, int n, int k, int z)
{
    EvexDeco d = { k > 0 ? k : 0, k > 0 && z, 0 };
    evex_rm(ll, pp, map, W, opc, reg, -1, base, idx, S, disp, n, &d);
}

/* op reg, vvvv, sym(%rip) (b: {1toN}) */
static void xc(int ll, int pp, int map, int W, int opc, int reg, int vvvv, Sym *sym, int b)
{
    EvexDeco d = { 0, 0, b };
    evex_rip(ll, pp, map, W, opc, reg, vvvv, &d);
    greloca(cur_text_section, sym, ind, R_X86_64_PC32, -4);
    gen_le32(0);
}

/* constant c in every lane of x (n bits of vector) */
static void xw_setbc(int x, int64_t c, int ew, int n)
{
    int ll = xw_ll(n), k;
    uint64_t v = c;
    if (ew < 64)
        v &= ((uint64_t)1 << ew) - 1;
    for (k = ew; k < 64; k *= 2)
        v |= v << k;
    if (!v) {
        if (x < 16)
            xv_rr(0, 1, 1, 0, 0xef, x, x, x);           /* vpxor %x, %x, %x */
        else
            xe(ll, 1, 1, 0, 0xef, x, x, x, 0, 0);
    } else if (v == ~(uint64_t)0) {
        xe(ll, 1, 3, 0, 0x25, x, x, x, 0, 0); g(0xff);  /* vpternlogd $255 */
    } else if ((uint32_t)v == v >> 32) {
        uint32_t w = (uint32_t)v;
        xc(ll, 1, 2, 0, 0x58, x, -1, xw_cst(&w, 4), 0);     /* vpbroadcastd c(%rip), %x */
    } else
        xc(ll, 1, 2, 1, 0x59, x, -1, xw_cst(&v, 8), 0);     /* vpbroadcastq */
}

/* the encoding of lane-wise operation op on lanes of ew bits: 66's, map
   and W in *map, *W; -1: none */
static int xw_opc(int op, int ew, int *map, int *W)
{
    int l = xw_lg(ew);
    *map = 1, *W = ew == 64;
    switch (op) {
    case IR_ADD: return l == 0 ? 0xfc : l == 1 ? 0xfd : l == 2 ? 0xfe : 0xd4;
    case IR_SUB: return 0xf8 + l;
    case IR_AND: return 0xdb;
    case IR_OR: return 0xeb;
    case IR_XOR: return 0xef;
    case XC_ANDN: return 0xdf;
    case IR_MUL:
        if (l == 1)
            return 0xd5;
        *map = 2;
        return 0x40;
    case XC_AVG: return l ? 0xe3 : 0xe0;
    case XC_ADDB: *W = 0; return 0xfc;
    case XC_SADBW: *W = 0; return 0xf6;
    case XC_MADDUBS: *map = 2, *W = 0; return 0x04;
    case XC_MADDWD: *W = 0; return 0xf5;
    case XC_UMUL32: *W = 1; return 0xf4;
    case XC_SMUL32: *map = 2, *W = 1; return 0x28;
    case XB_ADDUS: return l ? 0xdd : 0xdc;
    case XB_SUBUS: return l ? 0xd9 : 0xd8;
    case XB_MINS: if (l == 1) return 0xea; *map = 2; return l ? 0x39 : 0x38;
    case XB_MAXS: if (l == 1) return 0xee; *map = 2; return l ? 0x3d : 0x3c;
    case XB_MINU: if (l == 0) return 0xda; *map = 2; return l == 1 ? 0x3a : 0x3b;
    case XB_MAXU: if (l == 0) return 0xde; *map = 2; return l == 1 ? 0x3e : 0x3f;
    case XC_SHLV: *map = 2; if (l == 1) { *W = 1; return 0x12; } return 0x47;
    case XC_SHRV: *map = 2; if (l == 1) { *W = 1; return 0x10; } return 0x45;
    case XC_SARV: *map = 2; if (l == 1) { *W = 1; return 0x11; } return 0x46;
    case IR_ROL: *map = 2; return 0x15;
    case IR_ROR: *map = 2; return 0x14;
    }
    return -1;
}

static void xw_bin(int op, int ew, int ll, int d, int a, int b, int k, int z)
{
    int map, W, opc = xw_opc(op, ew, &map, &W);
    if (opc < 0)
        pecc_internal_error("xw_bin: no such operation");
    xe(ll, 1, map, W, opc, d, a, b, k, z);
}

/* reduction operation op of kind R on accumulators: d = a op b in the
   lanes k (t a temporary mask register) */
static void xw_rop(XWRed *R, int op, int ll, int d, int a, int b, int k, int t)
{
    int ew = R->ew, pd = ew == 64;
    if (R->kind == XR_MM && R->rmm >= 2) {
        /* xv_red's: b where it is the larger (smaller), a where either is
           a NaN; rmm 3: all ones there */
        if (R->rmm == 3) {
            xe(ll, pd, 1, pd, 0xc2, t, a, b, k, 0); g(3);           /* vcmpunordps */
        }
        xe(ll, pd, 1, pd, op == XB_MAXS ? 0x5f : 0x5d, d, b, a, k, 0);
        if (R->rmm == 3) {
            xe(ll, 1, 3, pd, 0x25, d, d, d, t, 0); g(0xff);         /* vpternlogd $255, %d{%t} */
        }
    } else if (R->fl)
        xe(ll, pd, 1, pd, op == IR_FMUL ? 0x59 : 0x58, d, a, b, k, 0);
    else
        xw_bin(op, ew, ll, d, a, b, k, 0);
}

/* the lanes of n bits of a, its upper half moved down to t */
static void xw_upper(int n, int t, int a)
{
    if (n == 512) {
        xe(2, 1, 3, 1, 0x3b, a, -1, t, 0, 0); g(1);         /* vextracti64x4 $1, %a, %t */
    } else if (n == 256) {
        xe(1, 1, 3, 0, 0x39, a, -1, t, 0, 0); g(1);         /* vextracti32x4 $1, %a, %t */
    } else if (n == 128) {
        xe(0, 1, 1, 0, 0x70, t, -1, a, 0, 0); g(0x4e);      /* vpshufd: the other qword */
    } else {
        /* vpsrlq $32, vpsrld $16, vpsrlw $8 */
        xe(0, 1, 1, n == 64, n == 64 ? 0x73 : n == 32 ? 0x72 : 0x71, 2, t, a, 0, 0); g(n / 2);
    }
}

static int xw_parts(XWProg *p, int ew, int L)
{
    return L * ew > p->VB ? L * ew / p->VB : 1;
}

/* vpmovsx, vpmovzx from s bits to e: the opcode */
static int xw_extop(int s, int e, int sx)
{
    int opc = s == 8 ? (e == 16 ? 0x30 : e == 32 ? 0x31 : 0x32) : s == 16 ? (e == 32 ? 0x33 : 0x34) : 0x35;
    return sx ? opc - 0x10 : opc;
}

/* a k instruction: op d, a, b (VEX.L1) on n lanes */
static void xw_kop(int opc, int d, int a, int b, int n)
{
    /* b 66.W0, w 0f.W0, d 66.W1, q 0f.W1 */
    xv_rr(1, n <= 8 || n == 32, 1, n > 16, opc, d, a, b);
}

/* the mask register with part j of mask op m for lanes of ew bits, L
   lanes a round (s, s + 1: mask registers to make it in) */
static int xw_k(XWProg *p, int m, int ew, int j, int L, int s)
{
    XWOp *o = &p->op[m];
    int Pm = xw_parts(p, o->ew, L), P = xw_parts(p, ew, L), r, i;
    if (Pm == P)
        return o->reg[j];
    if (Pm < P) {
        /* some of a wider mask's bits: kshiftr */
        r = P / Pm, i = j % r;
        if (!i)
            return o->reg[j / r];
        r = L / Pm;     /* (its lanes) */
        xv_rr(0, 1, 3, r == 16 || r == 64, r > 16 ? 0x31 : 0x30, s, -1, o->reg[j / (P / Pm)]);
        g(i * (L / P));
        return s;
    }
    /* two joined: kunpckbw, wd, dq (the high half first) */
    r = L / Pm;
    xv_rr(1, r == 8, 1, r == 32, 0x4b, s, o->reg[j * 2 + 1], o->reg[j * 2]);
    return s;
}

/* chunk i of sb bits of vector s, in t */
static void xw_piece(int t, int s, int sb, int i)
{
    if (sb == 256) {
        xe(2, 1, 3, 1, 0x3b, s, -1, t, 0, 0); g(i);         /* vextracti64x4 */
        return;
    }
    if (sb == 128 || i >= 2) {
        xe(2, 1, 3, 0, 0x39, s, -1, t, 0, 0); g(sb == 128 ? i : i / 2);     /* vextracti32x4 */
        s = t;
    }
    if (sb == 64 && (i & 1)) {
        xe(0, 1, 1, 0, 0x70, t, -1, s, 0, 0); g(0x4e);      /* vpshufd */
    }
}

/* t's low bits (64: i 1 only) into chunk i of d */
static void xw_place(int d, int t, int bits, int i)
{
    if (bits == 256)
        xe(2, 1, 3, 1, 0x3a, d, d, t, 0, 0);                /* vinserti64x4 */
    else if (bits == 128)
        xe(i > 1 ? 2 : 1, 1, 3, 0, 0x38, d, d, t, 0, 0);    /* vinserti32x4 */
    else {
        xe(0, 1, 1, 1, 0x6c, d, d, t, 0, 0);                /* vpunpcklqdq */
        return;
    }
    g(i);
}

/* d = the n lanes of s in the other order (idx: xw_kvec's constant) */
static void xw_reverse(XWProg *p, int d, int s, int idx, int ew, int n)
{
    if (ew > 8 || (vec_isa & ISA_AVX512VBMI))
        xe(2, 1, 2, ew == 16 || ew == 64, ew >= 32 ? 0x36 : 0x8d, d, idx, s, 0, 0);     /* vpermd/q, vpermw/b */
    else {
        xe(xw_ll(n * 8), 1, 2, 0, 0x00, d, s, idx, 0, 0);   /* vpshufb: in each 128 bits */
        if (n == 32) {
            xe(1, 1, 3, 1, 0x00, d, -1, d, 0, 0); g(0x4e);  /* vpermq */
        } else if (n == 64) {
            xe(2, 1, 3, 1, 0x43, d, d, d, 0, 0); g(0x1b);   /* vshufi64x2 */
        }
    }
    (void)p;
}

static void xs3(int ll, int pp, int map, int W, int opc, int reg, int vvvv, int s, int j, int k, int z);

/* conversion o, part j of its result */
static void xw_cvt(XWProg *p, XWOp *o, XWOp *a, int j, int L, int k)
{
    int ew = o->ew, sw = o->sw, P = xw_parts(p, ew, L), sP = xw_parts(p, sw, L), pp, map = 1, W, opc, i;
    int LP = L / xw_max(P, sP), ll = xw_ll(LP * xw_max(ew, sw));
    if (o->op == IR_FCVT) {
        /* vcvtps2pd (0f.W0 5a), vcvtpd2ps (66.W1 5a) */
        opc = 0x5a, W = sw == 64, pp = W;
    } else if (o->op == IR_SITOF) {
        /* from 32 (W0) or 64 (W1) bits: signed to ps 0f 5b, to pd f3 e6;
           unsigned to ps f2 7a, to pd f3 7a */
        W = sw == 64;
        opc = !o->sx ? 0x7a : ew == 32 ? 0x5b : 0xe6;
        pp = ew == 64 ? 2 : o->sx ? 0 : 3;
    } else {
        /* from ps (W0) or pd (W1), truncated (rounded: o->imm): to 32 bits
           f3 5b (66), 66.W1 e6 (f2); to 64 66 7a (7b); unsigned, to 32 0f
           78, to 64 66 78 */
        W = sw == 64;
        if (!o->sx)
            opc = 0x78, pp = ew == 64;
        else if (ew == 64)
            opc = o->imm ? 0x7b : 0x7a, pp = 1;
        else if (sw == 32)
            opc = 0x5b, pp = o->imm ? 1 : 2;
        else
            opc = 0xe6, pp = o->imm ? 3 : 1;
    }
    if (P >= sP) {
        int r = P / sP, s = a->reg[a->inv ? 0 : j / r];
        i = j % r;
        if (i) {
            xw_piece(p->tmp, s, LP * sw, i);
            s = p->tmp;
        }
        if (a->fold)
            xs3(ll, pp, map, W, opc, o->reg[j], -1, o->a, j, k, 1);
        else
            xe(ll, pp, map, W, opc, o->reg[j], -1, s, k, 1);
    } else
        for (i = 0; i < sP / P; i++) {
            /* (k's lanes: this result's, whose pieces each source gives) */
            int t = i ? p->tmp : o->reg[j];
            xe(ll, pp, map, W, opc, t, -1, a->reg[a->inv ? 0 : j * (sP / P) + i], 0, 0);
            if (i)
                xw_place(o->reg[j], t, LP * ew, i);
        }
}

/* rdx = min(rounds left, L1) */
static void xw_nmin(XWProg *p)
{
    g(0xba); gen_le32(p->L1);                           /* mov $L1, %edx */
    xs_rr(0, 0x39, 1, 1, 2, 1);                         /* cmp %rdx, %rcx */
    xs_rr(0, 0x420f, 2, 1, 2, 1);                       /* cmovb %rcx, %rdx */
}

/* the round being made (xw_round) */
static struct { XWProg *p; int *gr, nxr, xr, L, tail; } xw_c;

/* part j of access o: its base, index register and displacement */
static int xw_place_of(XWOp *o, int j, int *base, int *idx)
{
    int LP = xw_c.L / xw_parts(xw_c.p, o->ew, xw_c.L);
    *idx = xw_c.xr ? xw_c.xr : o->nx ? xw_c.nxr : 0, *base = o->arg >= 0 ? xw_c.gr[o->arg] : XR_RBP;
    if (xw_c.p->rev)
        return o->disp + (xw_c.tail ? 0 : (j * LP - (xw_c.L - 1)) * o->S);
    if (o->neg)
        return o->disp - ((j + 1) * LP - 1) * o->S;
    return o->disp + j * LP * o->S;
}

/* n bits (8 to 64) of register r from or to memory, no byte more */
static void xw_few(int st, int r, int base, int idx, int S, int off, int n)
{
    EvexDeco no = { 0 };
    if (n == 64)
        xm(0, st ? 1 : 2, 1, 1, st ? 0xd6 : 0x7e, r, base, idx, S, off, 8, 0, 0);   /* vmovq */
    else if (n == 32)
        xm(0, 1, 1, 0, st ? 0x7e : 0x6e, r, base, idx, S, off, 4, 0, 0);            /* vmovd */
    else if (st) {
        xm(0, 1, 3, 0, n == 16 ? 0x15 : 0x14, r, base, idx, S, off, n / 8, 0, 0); g(0);     /* vpextrw/b $0 */
    } else if (n == 16) {
        evex_rm(0, 1, 1, 0, 0xc4, r, r, base, idx, S, off, 2, &no); g(0);           /* vpinsrw $0 */
    } else {
        evex_rm(0, 1, 3, 0, 0x20, r, r, base, idx, S, off, 1, &no); g(0);           /* vpinsrb $0 */
    }
}

/* part j of load o in r, every lane read, no byte more */
static void xw_ldpart(XWOp *o, int j, int r)
{
    int LP = xw_c.L / xw_parts(xw_c.p, o->ew, xw_c.L), n = LP * o->nw, ll = xw_ll(LP * o->ew), base, idx;
    int off = xw_place_of(o, j, &base, &idx);
    if (n < 128 && (o->nw == o->ew || LP * o->ew < 128)) {
        xw_few(0, r, base, idx, o->S, off, n);
        if (o->nw < o->ew)
            xe(ll, 1, 2, 0, xw_extop(o->nw, o->ew, o->sx), r, -1, r, 0, 0);
    } else if (o->nw < o->ew)
        xm(ll, 1, 2, 0, xw_extop(o->nw, o->ew, o->sx), r, base, idx, o->S, off, n / 8, 0, 0);
    else
        xm(ll, o->ew >= 32 ? 2 : 3, 1, o->ew == 16 || o->ew == 64, 0x6f, r, base, idx, o->S, off, 16 << ll, 0, 0);
}

/* op reg{k}{z}, vvvv, part j of op s: its register, or the memory it is
   folded from */
static void xs3(int ll, int pp, int map, int W, int opc, int reg, int vvvv, int s, int j, int k, int z)
{
    XWOp *o = &xw_c.p->op[s];
    if (o->fold && !k && xw_c.L / xw_parts(xw_c.p, o->ew, xw_c.L) * o->ew < 128) {
        /* (fewer bytes than a register: xw_lower's halves) */
        xw_ldpart(o, j, xw_c.p->tmp);
        xe(ll, pp, map, W, opc, reg, vvvv, xw_c.p->tmp, k, z);
    } else if (o->fold) {
        int base, idx, disp = xw_place_of(o, j, &base, &idx);
        EvexDeco d = { k > 0 ? k : 0, k > 0 && z, 0 };
        /* (its lanes and the instruction's are as wide: xw_folds) */
        evex_rm(ll, pp, map, W, opc, reg, vvvv, base, idx, o->S, disp, xw_c.L / xw_parts(xw_c.p, o->ew, xw_c.L) * o->ew / 8, &d);
    } else
        xe(ll, pp, map, W, opc, reg, vvvv, o->reg[o->inv ? 0 : j], k, z);
}

/* the code of one round of L lanes (tail:
 under the mask k7 of the rounds
   left, at most L) */
static void xw_round(XWProg *p, int *gr, int nxr, int L, int tail, int kall)
{
    int k, j, xr = 0, ks = p->nkreg, VB = p->VB;
    if (tail && p->rev) {
        /* the lowest index of the round: rdx = i - rounds + 1 */
        int i = p->nx ? nxr : 0;
        if (p->U > 1) {
            xw_nmin(p);
            xs_rr(0, 0xf7, 1, 1, 3, 2);                     /* neg %rdx */
            xs_rr(0, 0x01, 1, 1, i, 2);                     /* add %i, %rdx */
        } else {
            xs_rr(0, 0x89, 1, 1, i, 2);                     /* mov %i, %rdx */
            xs_rr(0, 0x29, 1, 1, 1, 2);                     /* sub %rcx, %rdx */
        }
        xs_rr(0, 0xff, 1, 1, 0, 2);                         /* inc %rdx */
        xr = 2;
    }
    xw_c.p = p, xw_c.gr = gr, xw_c.nxr = nxr, xw_c.xr = xr, xw_c.L = L, xw_c.tail = tail;
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k], *a = o->a >= 0 ? &p->op[o->a] : NULL, *b = o->b >= 0 ? &p->op[o->b] : NULL;
        int ew = o->ew, P, LP, n, ll, W = ew == 64;
        if (o->kind == XZ_NONE || o->fold || o->inv || o->kind == XZ_BCAST || o->kind == XZ_KVEC || o->kind == XZ_IV)
            continue;
        P = xw_parts(p, ew, L), LP = L / P, n = LP * ew, ll = xw_ll(n);
        for (j = 0; j < P; j++) {
            int d = o->reg[j], ra = a ? a->reg[j] : -1, rb = b ? b->reg[j] : -1;
            int km = o->k >= 0 && o->kind != XZ_MBIN ? xw_k(p, o->k, ew, j, L, ks) : 0;
            int kt = km ? km : tail ? 7 : 0;    /* (the round's lanes) */
            switch (o->kind) {
            case XZ_LOAD: case XZ_STORE: {
                int S = o->S, idx, base, off = xw_place_of(o, j, &base, &idx), st = o->kind == XZ_STORE;
                int mn = LP * o->nw, r = d;
                if (o->cr) {
                    int gc = p->red[o->cr - 1].acc[0], q = o->nw < 32 ? 0 : o->nw == 64;
                    /* vpcompressd/q 8b, b/w 63: the lanes side by side; pext
                       of the mask by itself: as many low bits */
                    xe(ll, 1, 2, ew >= 32 ? W : ew == 16, ew >= 32 ? 0x8b : 0x63, ra, -1, p->tmp, km, 1);
                    evex_kmov_from(2, km, xw_max(LP, 8));
                    g(0xc4); g(0xe2); g(0xea); g(0xf5); g(0xd2);        /* pext %rdx, %rdx, %rdx */
                    evex_kmov_to(ks, 2, xw_max(LP, 8));
                    if (o->arg >= 0)
                        base = gr[o->arg], idx = gc;
                    else
                        base = gc, idx = -1;
                    if (o->nw < ew)     /* vpmovdb 31, vpmovdw 33 (f3) */
                        xm(ll, 2, 2, 0, o->nw == 8 ? 0x31 : 0x33, p->tmp, base, idx, S, o->disp, (16 << ll) * o->nw / ew, ks, 0);
                    else
                        xm(ll, ew >= 32 ? 2 : 3, 1, ew == 16 || q, 0x7f, p->tmp, base, idx, S, o->disp, 16 << ll, ks, 0);
                    break;
                }
                if (o->neg && km) {
                    /* (the lanes' mask in the memory's order: vpmovm2x,
                       turned, vpmovx2m) */
                    int W2 = ew == 16 || ew == 64;
                    xe(ll, 2, 2, W2, ew < 32 ? 0x28 : 0x38, p->tmp2, -1, km, 0, 0);
                    xw_reverse(p, p->tmp2, p->tmp2, p->op[o->c].reg[0], ew, LP);
                    xe(ll, 2, 2, W2, ew < 32 ? 0x29 : 0x39, ks, -1, p->tmp2, 0, 0);
                    if (n < 128) {
                        /* (no lane past the round's: kshiftl, kshiftr) */
                        int b = 128 / ew > 8;
                        xv_rr(0, 1, 3, b, 0x32, ks, -1, ks); g((b ? 16 : 8) - LP);
                        xv_rr(0, 1, 3, b, 0x30, ks, -1, ks); g((b ? 16 : 8) - LP);
                    }
                    kt = ks;
                } else if (o->neg && tail && !p->rev)
                    kt = p->ktop;       /* (the last lanes: the rounds' memory) */
                if (st) {
                    r = ra;
                    if (o->neg) {
                        xw_reverse(p, p->tmp, ra, p->op[o->c].reg[0], ew, LP);
                        r = p->tmp;
                    }
                } else if (o->bm)
                    kt = o->bk;
                if (!st && !kt && !o->bm)
                    xw_ldpart(o, j, r);
                else if (o->nw < ew)
                    /* vpmovzx/vpmovsx from memory */
                    xm(ll, 1, 2, 0, xw_extop(o->nw, ew, o->sx), r, base, idx, S, off, (16 << ll) * o->nw / ew, kt, 1);
                else if (!kt && mn < 128) {
                    /* (fewer bytes than a register: no more written) */
                    if (st)
                        xw_few(1, r, base, idx, S, off, mn);
                    else
                        pecc_internal_error("xw_round: a load with gaps of fewer than 16 bytes");
                } else {
                    /* vmovdqu8, 16 (f2), 32, 64 (f3) */
                    int w = o->bm ? 8 : ew;
                    xm(ll, w >= 32 ? 2 : 3, 1, w == 16 || w == 64, st ? 0x7f : 0x6f, r, base, idx, S, off, 16 << ll, kt, !st);
                }
                if (o->neg && !st)
                    xw_reverse(p, d, d, p->op[o->c].reg[0], ew, LP);
                break;
            }
            case XZ_BIN:
                if (o->op == XC_UMULH || o->op == XC_SMULH) {
                    /* the even lanes' products, the odd lanes', the upper halves of both */
                    int map = o->op == XC_UMULH ? 1 : 2, opc = o->op == XC_UMULH ? 0xf4 : 0x28;
                    xe(ll, 1, map, 1, opc, p->tmp, ra, rb, 0, 0);
                    xe(ll, 1, 1, 1, 0x73, 2, p->tmp2, ra, 0, 0); g(32);     /* vpsrlq $32 */
                    xe(ll, 1, map, 1, opc, p->tmp2, p->tmp2, rb, 0, 0);
                    xe(ll, 1, 1, 0, 0x70, d, -1, p->tmp, 0, 0); g(0xf5);    /* vpshufd: the odd lanes twice */
                    xe(ll, 1, 3, 0, 0x25, d, p->tmp2, p->op[o->c].reg[0], 0, 0); g(0xd8);  /* vpternlogd: c ? b : a */
                } else {
                    int map, W2, opc = xw_opc(o->op, ew, &map, &W2);
                    xs3(ll, 1, map, W2, opc, d, ra, o->b, j, b->fold ? kt : km, 1);
                }
                break;
            case XZ_SHI: {
                /* w 71, d 72, q 73; /2 /4 /6, vprol /1 */
                int e2 = ew == 8 ? 16 : ew;
                int opc = e2 == 16 ? 0x71 : e2 == 32 || o->op == IR_ASHR || o->op == IR_ROL ? 0x72 : 0x73;
                xs3(ll, 1, 1, e2 == 64, opc, o->op == IR_SHL ? 6 : o->op == IR_LSHR ? 2 : o->op == IR_ASHR ? 4 : 1, d, o->a, j,
                    a->fold ? kt : km, 1);
                g((int)o->imm);
                break;
            }
            case XZ_UN:
                if (o->op == IR_BSWAP)
                    xe(ll, 1, 2, 0, 0x00, d, ra, rb, 0, 0);                 /* vpshufb */
                else if (o->op == XC_ABS)
                    xs3(ll, 1, 2, W, 0x1c + xw_lg(ew), d, -1, o->a, j, a->fold ? kt : km, 1);
                else if (o->op == IR_LZCNT)
                    xs3(ll, 1, 2, W, 0x44, d, -1, o->a, j, a->fold ? kt : km, 1);
                else
                    xs3(ll, 1, 2, ew == 16 || W, ew < 32 ? 0x54 : 0x55, d, -1, o->a, j, a->fold ? kt : km, 1);   /* vpopcnt */
                break;
            case XZ_TERN: {
                int rc = p->op[o->c].reg[j];
                if (d != ra)
                    xe(ll, 1, 1, 0, 0x6f, d, -1, ra, 0, 0);                 /* vmovdqa32 */
                xe(ll, 1, 3, W, 0x25, d, rb, rc, km, 1); g((int)o->imm);
                break;
            }
            case XZ_M2V:
                xe(ll, ew >= 32 ? 2 : 3, 1, ew == 16 || W, 0x6f, d, -1, ra, km, 1);
                break;
            case XZ_SEL: {
                int m = xw_k(p, o->a, ew, j, L, ks), rc = p->op[o->c].reg[j];
                xe(ll, 1, 2, ew == 16 || W, ew < 32 ? 0x66 : 0x64, d, rc, rb, m, 0);        /* vpblendm: b in m's lanes */
                break;
            }
            case XZ_FBIN: {
                int opc = o->op == IR_FADD ? 0x58 : o->op == IR_FMUL ? 0x59 : o->op == IR_FDIV ? 0x5e
                        : o->op == IR_FSQRT ? 0x51 : o->op == XB_FMIN ? 0x5d : o->op == XB_FMAX ? 0x5f : 0x5c;
                if (o->op == IR_FROUND) {
                    xs3(ll, 1, 3, W, W ? 0x09 : 0x08, d, -1, o->a, j, kt, 1); g((int)o->imm & 15);    /* vrndscaleps/pd */
                } else
                    xs3(ll, W, 1, W, opc, d, o->op == IR_FSQRT ? -1 : ra, o->op == IR_FSQRT ? o->a : o->b, j, kt, 1);
                break;
            }
            case XZ_CVT:
                xw_cvt(p, o, a, j, L, kt);
                break;
            case XZ_EXT: {
                int sP = xw_parts(p, o->sw, L), r = P / sP, i = j % r, s = a->reg[a->inv ? 0 : j / r];
                int opc = o->sw == 8 ? (ew == 16 ? 0x30 : ew == 32 ? 0x31 : 0x32) : o->sw == 16 ? (ew == 32 ? 0x33 : 0x34) : 0x35;
                int sb = LP * o->sw;        /* (the source's bits for this part) */
                if (i) {
                    xw_piece(p->tmp, s, sb, i);
                    s = p->tmp;
                }
                xe(ll, 1, 2, 0, o->sx ? opc - 0x10 : opc, d, -1, s, 0, 0);
                break;
            }
            case XZ_TRUNC: {
                /* vpmovwb 30, db 31, qb 32, dw 33, qw 34, qd 35 (f3; the
                   source in ModRM.reg) */
                int sP = xw_parts(p, o->sw, L), r = sP / P, i;
                int opc = ew == 8 ? (o->sw == 16 ? 0x30 : o->sw == 32 ? 0x31 : 0x32) : ew == 16 ? (o->sw == 32 ? 0x33 : 0x34) : 0x35;
                int sl = L / sP;
                if (o->c >= 0) {
                    /* (xw_pairs) vpermd 36 of one register, vpermt2d 7e of two */
                    int ix = p->op[o->c].reg[0], s = a->reg[a->inv ? 0 : j * r], w = xw_ll(sl * 64);
                    if (r > 2)
                        pecc_internal_error("xw_round: lanes from more than two registers");
                    if (r == 1 && w)
                        xe(w, 1, 2, 0, 0x36, d, ix, s, 0, 0);
                    else {
                        xe(w, 1, 1, 1, 0x6f, d, -1, s, 0, 0);               /* vmovdqa64 */
                        xe(w, 1, 2, 0, 0x7e, d, ix, r == 1 ? s : a->reg[a->inv ? 0 : j * r + 1], 0, 0);
                    }
                    break;
                }
                for (i = 0; i < r; i++) {
                    int t = i ? p->tmp : d;
                    xe(xw_ll(sl * o->sw), 2, 2, 0, opc, a->reg[a->inv ? 0 : j * r + i], -1, t, 0, 0);
                    if (i)
                        xw_place(d, p->tmp, sl * ew, i);
                }
                break;
            }
            case XZ_CMP: {
                /* vpcmpd 1f, vpcmpud 1e, vpcmpb/w 3f, vpcmpub/uw 3e */
                int opc = (ew < 32 ? 0x3e : 0x1e) + o->sx;
                xs3(ll, 1, 3, ew == 16 || W, opc, d, ra, o->b, j, km ? km : tail || (kall && n < 128) ? 7 : 0, 0);
                g(o->op);
                break;
            }
            case XZ_FCMP:
                xs3(ll, W, 1, W, 0xc2, d, ra, o->b, j, km ? km : tail || (kall && n < 128) ? 7 : 0, 0);
                g((int)o->imm);
                break;
            case XZ_TEST:
                /* vptestmb/w 26, d/q 27 (66); vptestnm (f3) */
                xs3(ll, o->op ? 2 : 1, 2, ew == 16 || W, ew < 32 ? 0x26 : 0x27, d, ra, o->b, j,
                   km ? km : tail || (kall && n < 128) ? 7 : 0, 0);
                break;
            case XZ_MBIN: {
                int x = xw_k(p, o->a, ew, j, L, ks), y = xw_k(p, o->b, ew, j, L, ks + 1);
                xw_kop(o->op == IR_AND ? 0x41 : o->op == IR_OR ? 0x45 : 0x47, d, x, y, LP);
                break;
            }
            }
        }
    }
    /* the reductions; the counts last: they take rdx, which indexes a loop
       that goes down in its last round (a term may be in memory) */
    for (k = 0; k < 2 * p->nred; k++) {
        XWRed *R = &p->red[k % p->nred];
        int q, P = xw_parts(p, R->ew, L / R->div), pd = R->ew == 64;
        if ((R->kind == XR_CNT) != (k >= p->nred))
            continue;
        for (q = 0; q < R->nt; q++) {
            int tw = R->kind == XR_SAD || R->kind == XR_DPB ? 8 : R->kind == XR_MADD ? 16 : R->ew;  /* (the term's lanes) */
            XWOp *x = R->t[q].x >= 0 ? &p->op[R->t[q].x] : NULL, *y = R->t[q].y >= 0 ? &p->op[R->t[q].y] : NULL, *m = R->t[q].m >= 0 ? &p->op[R->t[q].m] : NULL;
            if (R->kind == XR_CNT) {
                int Pm = xw_parts(p, m->ew, L), lp = L / Pm;
                for (j = 0; j < Pm; j++) {
                    evex_kmov_from(2, m->reg[j], lp <= 8 ? 8 : lp);
                    xs_rr(0xf3, 0xb80f, 2, lp > 32, 2, 2);              /* popcnt %rdx, %rdx */
                    if (R->step > 1) {
                        xs_rr(0, 0xc1, 1, 1, 4, 2); g(xw_lg(R->step * 8));      /* shl $, %rdx */
                    }
                    xs_rr(0, R->t[q].sub ? 0x29 : 0x01, 1, pd || R->step, 2, R->acc[0]);     /* add %rdx, %acc */
                }
                continue;
            }
            for (j = 0; j < P; j++) {
                int n = L / P * tw, ll = xw_ll(n), rx = x->reg[j], ry = y ? y->reg[j] : -1, acc = R->acc[j], op = R->op;
                /* (vpsadbw adds up 8 bytes, vpdpbusd 4: with fewer in a round
                   the others are no zeroes) */
                int km = m ? xw_k(p, R->t[q].m, tw, j, L, ks)
                       : tail || (kall && L < (R->kind == XR_SAD ? 8 : R->kind == XR_DPB ? 4 : 0)) ? 7 : 0;
                if (R->t[q].sub)
                    op = IR_SUB;
                /* (the last rounds, fewer lanes than the accumulator's: all of it) */
                if (tail && p->U > 1)
                    ll = xw_ll(p->VB);
                switch (R->kind) {
                case XR_BIN:
                    if (x->fold) {
                        int map, W2, opc = R->fl ? (op == IR_FMUL ? 0x59 : op == IR_SUB ? 0x5c : 0x58) : xw_opc(op, R->ew, &map, &W2);
                        if (R->fl)
                            xs3(ll, pd, 1, pd, opc, acc, acc, R->t[q].x, j, km, 0);
                        else
                            xs3(ll, 1, map, W2, opc, acc, acc, R->t[q].x, j, km, 0);
                        break;
                    }
                    if (km && tw < 32 && (op == IR_AND || op == IR_OR || op == IR_XOR)) {
                        /* (no such masks: the others' lanes the identity) */
                        if (op == IR_AND)
                            xw_setbc(p->tmp, -1, 32, n);
                        xe(ll, 3, 1, tw == 16, 0x6f, p->tmp, -1, rx, km, op != IR_AND);
                        rx = p->tmp, km = 0;
                    }
                    xw_rop(R, op, ll, acc, acc, rx, km, ks + 1);
                    break;
                case XR_MM:
                    if (x->fold) {
                        int map, W2, opc = xw_opc(op, R->ew, &map, &W2);
                        xs3(ll, 1, map, W2, opc, acc, acc, R->t[q].x, j, km, 0);
                        break;
                    }
                    xw_rop(R, op, ll, acc, acc, rx, km, ks + 1);
                    break;
                case XR_ORD: {
                    /* (a lane left out: -0.0 added) */
                    int top, i, lp = L / P;
                    if (m) {
                        xw_setbc(p->tmp, pd ? INT64_MIN : 0x80000000LL, R->ew, n);
                        xe(ll, pd, 1, pd, 0x28, p->tmp, -1, rx, km, 0);     /* vmovaps %x, %tmp{%k} */
                        rx = p->tmp;
                    }
                    if (tail) {
                        xs_rr(0, 0x89, 1, 0, 1, 2);                         /* mov %ecx, %edx */
                        if (rx != p->tmp)
                            xe(ll, 0, 1, 0, 0x28, p->tmp, -1, rx, 0, 0);
                        top = ind;
                        xe(0, pd ? 3 : 2, 1, pd, 0x58, acc, R->swap ? p->tmp : acc, R->swap ? acc : p->tmp, 0, 0);
                        xe(ll, 1, 3, pd, 0x03, p->tmp, p->tmp, p->tmp, 0, 0); g(1);     /* valignd/q $1: the next lane */
                        xs_rr(0, 0xff, 1, 0, 1, 2);                         /* dec %edx */
                        g(0x75); g(top - (ind + 1));                        /* jnz */
                        break;
                    }
                    for (i = 0; i < lp; i++) {
                        int per = 128 / R->ew, l = i % per, r = rx;
                        if (i >= per) {
                            if (!l) {
                                xe(ll, 1, 3, 0, 0x39, rx, -1, p->tmp2, 0, 0); g(i / per);   /* vextracti32x4 */
                            }
                            r = p->tmp2;
                        }
                        if (l) {
                            int t = p->tmp == rx ? p->tmp3 : p->tmp;
                            xe(0, 1, 1, 0, 0x70, t, -1, r, 0, 0); g(pd ? 0x4e : l);     /* vpshufd: lane l to 0 */
                            r = t;
                        }
                        xe(0, pd ? 3 : 2, 1, pd, 0x58, acc, R->swap ? r : acc, R->swap ? acc : r, 0, 0);    /* vaddss/sd */
                    }
                    break;
                }
                case XR_SAD: case XR_MADD: case XR_DPB: {
                    /* (a lane left out: 0; a load under the same mask has it) */
                    if (km && !(x->kind == XZ_LOAD && !x->bm && (m ? x->k == R->t[q].m : x->k < 0 || tail))) {
                        xe(ll, 3, 1, tw == 16, 0x6f, p->tmp, -1, rx, km, 1);
                        rx = p->tmp;
                    }
                    if (R->kind == XR_DPB) {
                        xe(ll, 1, 2, 0, 0x50, acc, rx, ry, 0, 0);               /* vpdpbusd */
                        break;
                    }
                    if (R->kind == XR_SAD) {
                        if (km && !xw_isbc(p, R->t[q].y, 0)
                            && !(y->kind == XZ_LOAD && !y->bm && (m ? y->k == R->t[q].m : y->k < 0 || tail))) {
                            xe(ll, 3, 1, 0, 0x6f, p->tmp2, -1, ry, km, 1);
                            ry = p->tmp2;
                        }
                        xe(ll, 1, 1, 0, 0xf6, p->tmp, rx, ry, 0, 0);            /* vpsadbw */
                    } else
                        xe(ll, 1, 1, 0, 0xf5, p->tmp, rx, ry, 0, 0);            /* vpmaddwd */
                    xw_bin(op, R->ew, ll, acc, acc, p->tmp, 0, 0);
                    break;
                }
                }
            }
        }
    }
    (void)VB;
}

/* add (op 0), sub (5), cmp (7) $c, %r, of 64 bits */
static void xw_alu(int op, int r, int c)
{
    int b = c == (signed char)c;
    xs_rr(0, b ? 0x83 : 0x81, 1, 1, op, r);
    if (b)
        g(c);
    else
        gen_le32(c);
}

/* the counter's lanes o, part j, L rounds on */
static void xw_ivstep(XWProg *p, XWOp *o, int j, int L)
{
    int64_t v = p->down ? -L : L;
    int32_t v32 = (int32_t)v;
    int d = o->ew == 64;
    /* (no wider than its lanes: 512 bits are two halves on some CPUs) */
    xc(xw_ll(xw_max(128, xw_min(p->VB, p->U * p->L1 * o->ew))), 1, 1, d, d ? 0xd4 : 0xfe, o->reg[j], o->reg[j], d ? xw_cst(&v, 8) : xw_cst(&v32, 4), 1);
}

/* the general registers: the index rax, the rounds left rcx, rdx free;
   the bases, the counts and the negated index in these (the last five
   kept in vector registers meanwhile) */
static const signed char xw_gp[11] = { 6, 7, 8, 9, 10, 11, 3, 12, 13, 14, 15 };

/* vector and mask registers for p's ops: 0 when they do not fit */
static int xw_alloc(XWProg *p)
{
    int last[XW_MAXOPS], own[32], kown[8], k, j, r, n, *q[4], L = p->U * p->L1, scr = p->U > 1, pass, top = 0;
    for (r = 0; r < 32; r++)
        own[r] = -1;
    for (r = 0; r < 8; r++)
        kown[r] = -1;
    for (r = 0; r < p->nsave; r++)
        own[31 - r] = 1 << 20;  /* (xw_lower keeps the caller's registers there) */
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k];
        last[k] = k;
        if (!o->kind)
            continue;
        for (n = xw_opnd(o, q), j = 0; j < n; j++)
            last[*q[j]] = k;
        if (o->neg)
            top = 1;
        if ((o->neg && o->k >= 0) || o->cr)
            scr = 1;        /* (a mask turned, the kept lanes': beside the tail's) */
    }
    for (k = 0; k < p->nops; k++)
        if (p->op[k].inv || p->op[k].kind == XZ_IV)
            last[k] = 1 << 20;
    for (k = 0; k < p->nred; k++)
        for (j = 0; j < p->red[k].nt; j++) {
            int v[3] = { p->red[k].kind == XR_CNT ? -1 : p->red[k].t[j].x, p->red[k].t[j].y, p->red[k].t[j].m }, i;
            for (i = 0; i < 3; i++)
                if (v[i] >= 0 && last[v[i]] < p->nops)
                    last[v[i]] = p->nops;
        }
#define XW_TAKE(R, who) do { for (r = 0; r < 32 && own[r] >= 0; r++) ; if (r == 32) return 0; own[r] = (who); (R) = r; } while (0)
    /* the accumulators, then what comes in registers (their numbers low:
       xs_pmove's) */
    for (k = 0; k < p->nred; k++) {
        if (p->red[k].kind != XR_CNT)
            XW_TAKE(p->red[k].acc[0], 1 << 20);
        if (p->red[k].kind == XR_MM && p->red[k].rmm == 3)
            scr = 1;
    }
    for (pass = 0; pass < 2; pass++)
        for (k = 0; k < p->nops; k++)
            if (p->op[k].inv && p->op[k].kind && (p->op[k].kind == XZ_BCAST && p->op[k].arg >= 0) == !pass) {
                XW_TAKE(p->op[k].reg[0], k);
                if (!pass && r > 13)
                    return 0;
                for (j = 1; j < XW_MAXPART; j++)
                    p->op[k].reg[j] = p->op[k].reg[0];
            }
    for (k = 0; k < p->nred; k++)
        if (p->red[k].kind != XR_CNT)
            for (j = 1; j < xw_parts(p, p->red[k].ew, L / p->red[k].div); j++)
                XW_TAKE(p->red[k].acc[j], 1 << 20);
    /* (the counter's lanes: kept from one round to the next) */
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XZ_IV)
            for (j = 0; j < xw_parts(p, p->op[k].ew, L); j++)
                XW_TAKE(p->op[k].reg[j], 1 << 20);
    p->tmp3 = 0;
    XW_TAKE(p->tmp, 1 << 20);
    XW_TAKE(p->tmp2, 1 << 20);
    for (k = 0; k < p->nred; k++)
        if (p->red[k].kind == XR_ORD && p->red[k].t[0].m >= 0 && !p->tmp3)
            XW_TAKE(p->tmp3, 1 << 20);
    p->nkreg = 1;
    /* (the constant masks of loads with gaps) */
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XZ_LOAD && p->op[k].bm) {
            for (j = 0; j < k; j++)
                if (p->op[j].kind == XZ_LOAD && p->op[j].bm == p->op[k].bm && p->op[j].S == p->op[k].S)
                    break;
            if (j < k)
                p->op[k].bk = p->op[j].bk;
            else if (p->nkreg == 7)
                return 0;
            else
                p->op[k].bk = p->nkreg, kown[p->nkreg++] = 1 << 20;
        }
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k];
        int P;
        if (!o->kind || o->inv || o->kind == XZ_STORE || o->kind == XZ_IV || o->fold)
            continue;
        P = xw_parts(p, o->ew, L);
        for (r = 0; r < 32; r++)
            if (own[r] >= 0 && own[r] < p->nops && (last[own[r]] < k || (last[own[r]] == k && P == 1 && p->U == 1
                                                                       && (o->kind != XZ_TERN || own[r] == o->a))))
                own[r] = -1;
        for (r = 1; r < 8; r++)
            if (kown[r] >= 0 && kown[r] < p->nops && (last[kown[r]] < k || (last[kown[r]] == k && p->U == 1)))
                kown[r] = -1;
        for (j = 0; j < P; j++)
            if (o->mask) {
                for (r = 1; r < 7 && kown[r] >= 0; r++)
                    ;
                if (r == 7)
                    return 0;
                kown[r] = k, o->reg[j] = r;
                p->nkreg = xw_max(p->nkreg, r + 1);
            } else if (o->kind == XZ_TERN && !j && P == 1 && p->U == 1 && own[(int)p->op[o->a].reg[0]] == -1)
                own[(int)(o->reg[0] = p->op[o->a].reg[0])] = k;
            else
                XW_TAKE(o->reg[j], k);
    }
    k = p->nkreg + (scr ? 2 : 0);
    p->ktop = top ? k++ : 0;
    return k <= 7;
#undef XW_TAKE
}

/* the start of a loop's address registers, constants and accumulators,
   the rounds, the tail, the results */
static void xw_lower(XLow *W, IRIns *in)
{
    IRFunc *f = W->f;
    XWProg *p = f->vprog[in->imm];
    IRBlock *bl = &f->b[f->v[in->dst].block];
    XMov m[XW_MAXAUX + XW_MAXRED];
    int gr[XW_MAXAUX], ng = 0, k, j, r, nm = 0, L = p->U * p->L1, L1 = p->L1, VB = p->VB, nxr = -1, j1 = -1, j2 = -1, top, cs;
    int main_ = p->crounds < 0 || p->crounds >= L, tail = !p->notail && (p->crounds < 0 || p->crounds % L), once = p->crounds >= 0 && p->crounds < 2 * L;
    int used = 0, resr[XW_MAXRED], kall = p->kall;
    unsigned long nrel = 0;
#define XW_REC(t, c) do { IR_GROW(W->vl, W->nvl, W->avl); W->vl[W->nvl].top = (t), W->vl[W->nvl].cs = (c), W->vl[W->nvl++].je = ind; } while (0)
#define XW_PAD() do { if (W->vpad && W->nvl < W->nvpad && W->vpad[W->nvl]) xs_nops(W->vpad[W->nvl]); } while (0)
    gr[0] = 0, gr[1] = 1;
    for (r = 3; r > 0; r -= 2)
        for (k = 2; k < p->naux; k++)
            if (p->auxk[k] == r)
                gr[k] = xw_gp[ng++];
            else if (r == 3)
                gr[k] = -1;
    if (p->nx)
        nxr = xw_gp[ng++];
    for (k = 0; k < p->nsave; k++)
        xe(0, 1, 1, 1, 0x6e, 31 - k, -1, xw_gp[6 + k], 0, 0);       /* vmovq */
    /* the values into registers */
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XZ_BCAST && p->op[k].arg >= 0) {
            int a = p->op[k].arg;
            /* (one value in lanes of two widths: from the first) */
            if (gr[a] < 0)
                gr[a] = XL_X + p->op[k].reg[0];
        }
    for (k = 0; k < p->nred; k++) {
        XWRed *R = &p->red[k];
        if (R->aux < 0)
            continue;
        if (p->auxk[R->aux] == 4)
            gr[R->aux] = XL_X + R->acc[0];
        else {
            used |= 1 << gr[R->aux];
            if (R->kind == XR_CNT)
                R->acc[0] = gr[R->aux];
        }
    }
    for (k = 0; k < p->naux; k++)
        if (gr[k] >= 0)
            m[nm].s = xs_loc(W, in->aux[k]), m[nm++].d = gr[k];
    xs_pmove(W, m, nm);
    if (p->nx) {
        xs_rr(0, 0x89, 1, 1, 0, nxr);                   /* mov %rax, %nx */
        xs_rr(0, 0xf7, 1, 1, 3, nxr);                   /* neg %nx */
    }
    /* what stays: broadcasts, constant vectors, values of them */
    for (k = p->nops - 1; k >= 0; k--) {
        /* (a value's lanes made in other registers first) */
        XWOp *o = &p->op[k];
        if (o->kind == XZ_BCAST && o->arg >= 0) {
            static const unsigned char opc[4] = { 0x78, 0x79, 0x58, 0x59 };
            if (gr[o->arg] == XL_X + o->reg[0])
                continue;
            xe(xw_ll(VB), 1, 2, o->ew == 64, opc[xw_lg(o->ew)], o->reg[0], -1, gr[o->arg] - XL_X, 0, 0);
        }
    }
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k];
        int d = o->reg[0], ew = o->ew, ll = xw_ll(VB);
        if (o->kind == XZ_BCAST && o->arg >= 0) {
            static const unsigned char opc[4] = { 0x78, 0x79, 0x58, 0x59 };
            if (gr[o->arg] == XL_X + d)
                xe(ll, 1, 2, ew == 64, opc[xw_lg(ew)], d, -1, d, 0, 0);     /* vpbroadcast */
        } else if (o->kind == XZ_BCAST)
            xw_setbc(d, o->imm, ew, VB);
        else if (o->kind == XZ_KVEC) {
            unsigned char b[64];
            int n = L1;
            if (o->op == XK_BSWAP) {
                for (j = 0; j < 16; j++)
                    b[j] = j ^ (ew / 8 - 1);
                xc(ll, 1, 2, 0, VB > 128 ? 0x5a : 0x59, d, -1, xw_cst(b, VB > 128 ? 16 : 8), 0);   /* vbroadcasti32x4 */
                if (VB <= 128) {
                    xc(0, 2, 1, 0, 0x6f, d, -1, xw_cst(b, 16), 0);
                }
            } else if (o->op == XK_POP) {
                for (j = 0; j < 16; j++)
                    b[j] = (j & 1) + (j >> 1 & 1) + (j >> 2 & 1) + (j >> 3);
                if (VB > 128)
                    xc(ll, 1, 2, 0, 0x5a, d, -1, xw_cst(b, 16), 0);     /* vbroadcasti32x4 */
                else
                    xc(0, 2, 1, 0, 0x6f, d, -1, xw_cst(b, 16), 0);
            } else if (o->op == XK_ODD)
                xw_setbc(d, (int64_t)0xffffffff00000000ull, 64, VB);
            else if (o->op == XK_EVENS || o->op == XK_ODDS) {
                memset(b, 0, sizeof b);
                for (j = 0; j < 16; j++)
                    b[j * 4] = 2 * j + (o->op == XK_ODDS);
                xc(2, 2, 1, 1, 0x6f, d, -1, xw_cst(b, 64), 0);              /* vmovdqu64 */
            } else {
                memset(b, 0, sizeof b);
                for (j = 0; j < 512 / ew; j++) {
                    int v = ew == 8 && !(vec_isa & ISA_AVX512VBMI) ? (n < 16 ? n - 1 - j : 15 - j % 16) & 15 : j < n ? n - 1 - j : 0;
                    b[j * ew / 8] = v;
                }
                xc(2, 2, 1, 1, 0x6f, d, -1, xw_cst(b, 64), 0);              /* vmovdqu64 */
            }
        } else if (o->kind == XZ_IV) {
            for (j = 0; j < xw_parts(p, ew, L); j++) {
                int64_t v[8];
                int32_t v32[16];
                int i, per = xw_min(L, VB / ew);
                r = o->reg[j];
                memset(v, 0, sizeof v), memset(v32, 0, sizeof v32);
                for (i = 0; i < per; i++)
                    if (ew == 64)
                        v[i] = (j * per + i) * (p->down ? -1 : 1);
                    else
                        v32[i] = (j * per + i) * (p->down ? -1 : 1);
                xe(ll, 1, 2, ew == 64, 0x7c, r, -1, 0, 0, 0);               /* vpbroadcastd/q %rax */
                xc(ll, 1, 1, ew == 64, ew == 64 ? 0xd4 : 0xfe, r, r,
                   xw_cst(ew == 64 ? (void *)v : (void *)v32, VB / 8), 0);   /* vpaddd/q c(%rip) */
            }
        } else if (o->kind == XZ_LOAD && o->bm && main_) {
            uint64_t v = o->bm;
            for (j = o->S; j < 64; j *= 2)
                v |= v << j;
            j = L / xw_parts(p, ew, L) * o->S;
            if (j < 64)
                v &= ((uint64_t)1 << j) - 1;        /* (no byte past the round's) */
            for (j = 0; j < k; j++)
                if (p->op[j].kind == XZ_LOAD && p->op[j].bm && p->op[j].bk == o->bk)
                    break;
            if (j == k) {
                g(0x48); g(0xba); gen_le64(v);          /* movabs $v, %rdx */
                evex_kmov_to(o->bk, 2, VB / 8);
            }
        }
    }
    /* the accumulators */
    for (k = 0; k < p->nred; k++) {
        XWRed *R = &p->red[k];
        int P = xw_parts(p, R->ew, L / R->div), a = R->acc[0], ew = R->ew;
        if (R->kind == XR_CNT || R->kind == XR_ORD)
            continue;
        for (j = 0; j < P; j++) {
            r = R->acc[j];
            if (R->kind == XR_MM) {
                int64_t e;
                if (R->rmm >= 2)
                    e = (ew == 64 ? 0x7ff0000000000000ll : 0x7f800000) | (R->op == XB_MAXS ? ew == 64 ? INT64_MIN : 0x80000000ll : 0);
                else
                    e = R->op == XB_MAXU ? 0 : R->op == XB_MINU ? -1 : R->op == XB_MAXS ? (int64_t)((uint64_t)-1 << (ew - 1))
                        : (int64_t)(((uint64_t)1 << (ew - 1)) - 1);
                xw_setbc(r, e, ew, VB);
            } else if (R->fl) {
                /* (-0.0: x + -0.0 is x; the start in the lowest lane) */
                int64_t e = R->op == IR_FMUL ? (ew == 64 ? 0x3ff0000000000000ll : 0x3f800000) : ew == 64 ? INT64_MIN : 0x80000000ll;
                if (j)
                    xw_setbc(r, e, ew, VB);
                else {
                    int32_t e32 = (int32_t)e;
                    EvexDeco d = { 7, 0, 0 };
                    Sym *s = ew == 64 ? xw_cst(&e, 8) : xw_cst(&e32, 4);
                    g(0xba); gen_le32(-2);
                    evex_kmov_to(7, 2, 16);
                    evex_rip(xw_ll(VB), 1, 2, ew == 64, ew == 64 ? 0x59 : 0x58, r, -1, &d);   /* vpbroadcastd/q c(%rip), %r{%k7} */
                    greloca(cur_text_section, s, ind, R_X86_64_PC32, -4);
                    gen_le32(0);
                }
            } else if (R->op == IR_MUL)
                xw_setbc(r, 1, ew, VB);
            else if (R->op == IR_AND) {
                if (!j && R->aux >= 0)
                    xe(xw_ll(VB), 1, 2, ew == 64, ew == 64 ? 0x59 : ew == 32 ? 0x58 : ew == 16 ? 0x79 : 0x78, a, -1, a, 0, 0);
                else
                    xw_setbc(r, j ? -1 : R->imm, ew, VB);
            } else if (j || (R->aux < 0 && !R->imm))
                xw_setbc(r, 0, ew, VB);
            else if (R->aux < 0) {
                if ((uint64_t)R->imm <= 0xffffffffull) {
                    g(0xba); gen_le32((int)R->imm);     /* mov $start, %edx */
                } else {
                    g(0x48); g(0xba); gen_le64(R->imm);
                }
                xe(0, 1, 1, 1, 0x6e, a, -1, 2, 0, 0);   /* vmovq %rdx, %a */
            } else
                xe(0, 2, 1, 1, 0x7e, a, -1, a, 0, 0);   /* vmovq: the other lanes 0 */
        }
    }
    /* the rounds of L lanes */
    if (main_) {
        if (kall) {
            g(0xba); gen_le32((1 << L) - 1);            /* (L below 16: lanes of fewer than 128 bits) */
            evex_kmov_to(7, 2, 16);
        }
        if (p->crounds < 0) {
            xw_alu(7, 1, L);           /* cmp $L, %rcx (L at most 64: below) */
            g(0x0f); g(0x82); j1 = ind; gen_le32(0);    /* jb tail */
        }
        if (!once) {
            xw_alu(5, 1, L);           /* sub $L, %rcx */
            XW_PAD();
        }
        top = ind;
        xw_round(p, gr, nxr, L, 0, kall);
        if (!once || tail || p->nred) {
            for (k = 0; k < p->nops; k++)
                if (p->op[k].kind == XZ_IV && (!once || tail))
                    for (j = 0; j < xw_parts(p, p->op[k].ew, L); j++)
                        xw_ivstep(p, &p->op[k], j, L);
            if (p->x) {
                xw_alu(p->down ? 5 : 0, 0, L);     /* add $L, %rax (down: sub) */
            }
            if (p->nx) {
                xw_alu(p->down ? 0 : 5, nxr, L);
            }
        }
        cs = ind;
        xw_alu(5, 1, L);               /* sub $L, %rcx */
        if (!once) {
            if (W->lshort && top - (ind + 2) >= -128) {
                g(0x73); g(top - (ind + 1));            /* jae top */
            } else {
                g(0x0f); g(0x83); gen_le32(top - (ind + 4));
            }
            XW_REC(top, cs);
            if (tail) {
                xw_alu(0, 1, L);       /* add $L, %rcx */
            }
        }
        for (k = 0; k < p->nred; k++) {
            XWRed *R = &p->red[k];
            int P = R->kind == XR_CNT ? 1 : xw_parts(p, R->ew, L / R->div);
            for (j = P / 2; j; j /= 2)
                for (r = 0; r < j; r++)
                    xw_rop(R, R->op, xw_ll(VB), R->acc[r], R->acc[r], R->acc[r + j], 0, p->nkreg + 1);
        }
        if (j1 >= 0)
            write32le(cur_text_section->data + j1, ind - (j1 + 4));
    }
    if (tail && p->halves) {
        for (r = L1 / 2; r; r /= 2) {
            if (p->crounds >= 0 ? !(p->crounds & r) : 0)
                continue;
            if (p->crounds < 0) {
                g(0xf6); g(0xc1); g(r);                 /* test $r, %cl */
                g(0x0f); g(0x84); j2 = ind; gen_le32(0);        /* je */
                nrel = cur_text_section->reloc ? cur_text_section->reloc->data_offset : 0;
                j1 = ind;
            }
            xw_round(p, gr, nxr, r, 0, 0);
            if (r > 1) {
                for (k = 0; k < p->nops; k++)
                    if (p->op[k].kind == XZ_IV)
                        xw_ivstep(p, &p->op[k], 0, r);
                if (p->x)
                    xw_alu(p->down ? 5 : 0, 0, r);
                if (p->nx)
                    xw_alu(p->down ? 0 : 5, nxr, r);
            }
            if (p->crounds < 0) {
                if (ind - j1 < 128 && nrel == (cur_text_section->reloc ? cur_text_section->reloc->data_offset : 0)) {
                    /* (as a jump of two bytes; no relocation moves with it) */
                    memmove(cur_text_section->data + j2, cur_text_section->data + j1, ind - j1);
                    cur_text_section->data[j2 - 2] = 0x74, cur_text_section->data[j2 - 1] = ind - j1;
                    ind -= 4;
                } else
                    write32le(cur_text_section->data + j2, ind - j1);
            }
        }
    }
    if (tail && !p->halves) {
        if (p->crounds < 0) {
            xs_rr(0, 0x85, 1, 1, 1, 1);                 /* test %rcx, %rcx */
            g(0x0f); g(0x84); j2 = ind; gen_le32(0);    /* je done */
        }
        if (p->U > 1)
            XW_PAD();
        top = ind;
        /* k7 = the rounds left, at most L1 (bzhi: past its width, all) */
        {
            int w = L1 > 32 || (p->U > 1 && L > 32), any = 0;
            if (w)
                g(0x48);
            g(w ? 0xc7 : 0xba);
            if (w)
                g(0xc2);
            gen_le32(-1);                               /* mov $-1, %rdx */
            xv_rr(0, 0, 2, w, 0xf5, 2, 1, 2);           /* bzhi %rcx, %rdx, %rdx */
            if (L1 < 8 && p->U > 1) {
                xs_rr(0, 0x83, 1, 0, 4, 2); g((1 << L1) - 1);   /* and */
            }
            evex_kmov_to(7, 2, L1 <= 8 ? 8 : L1);
            for (k = 0; k < p->nops; k++)
                if (p->op[k].kind == XZ_LOAD && p->op[k].bm && !(any >> p->op[k].bk & 1)) {
                    /* (the bytes of the lanes read) */
                    uint64_t v = p->op[k].bm;
                    int sh = p->op[k].S == 8 ? 3 : p->op[k].S == 4 ? 2 : 1;
                    any |= 1 << p->op[k].bk;
                    for (j = p->op[k].S; j < 64; j *= 2)
                        v |= v << j;
                    g(0x48); g(0xba); gen_le64(v);
                    xs_rr(0, 0xc1, 1, 1, 4, 1); g(sh);          /* shl $sh, %rcx */
                    xv_rr(0, 0, 2, 1, 0xf5, 2, 1, 2);           /* bzhi */
                    xs_rr(0, 0xc1, 1, 1, 5, 1); g(sh);          /* shr $sh, %rcx */
                    evex_kmov_to(p->op[k].bk, 2, VB / 8);
                }
            if (p->ktop) {
                /* the last lanes, as many: (-1 << L1 - 1) >> rounds - 1 */
                g(0x48); g(0xba); gen_le64((uint64_t)-1 << (L1 - 1));
                xs_rr(0, 0xff, 1, 1, 1, 1);                     /* dec %rcx */
                xv_rr(0, 2, 2, 1, 0xf7, 2, 1, 2);               /* sarx %rcx, %rdx, %rdx */
                xs_rr(0, 0xff, 1, 1, 0, 1);                     /* inc %rcx */
                if (L1 < 8) {
                    xs_rr(0, 0x83, 1, 0, 4, 2); g((1 << L1) - 1);   /* and */
                }
                evex_kmov_to(p->ktop, 2, L1 <= 8 ? 8 : L1);
            }
        }
        xw_round(p, gr, nxr, L1, 1, 0);
        if (p->U > 1) {
            for (k = 0; k < p->nops; k++)
                if (p->op[k].kind == XZ_IV)
                    xw_ivstep(p, &p->op[k], 0, L1);
            if (p->x) {
                xw_alu(p->down ? 5 : 0, 0, L1);
            }
            if (p->nx) {
                xw_alu(p->down ? 0 : 5, nxr, L1);
            }
            cs = ind;
            xw_alu(5, 1, L1);          /* sub $L1, %rcx */
            if (W->lshort && top - (ind + 2) >= -128) {
                g(0x77); g(top - (ind + 1));            /* ja */
            } else {
                g(0x0f); g(0x87); gen_le32(top - (ind + 4));
            }
            XW_REC(top, cs);
        }
        if (j2 >= 0)
            write32le(cur_text_section->data + j2, ind - (j2 + 4));
    }
    /* the results: the lanes of each accumulator made one */
    for (k = 0; k < p->nred; k++) {
        XWRed *R = &p->red[k];
        int a = R->acc[0], ew = R->ew, n = xw_min(VB, L / R->div * ew), t = p->tmp;
        if (R->kind == XR_CNT) {
            resr[k] = a;
            continue;
        }
        if (R->kind != XR_ORD)
            for (; n > ew; n /= 2) {
                if (n == 128 && ew < 32 && R->kind == XR_MM) {
                    /* vphminposuw: the least of eight unsigned words, the
                       others' order made that by an xor (bytes: the lesser
                       of each two first) */
                    int64_t f = R->op == XB_MINU ? 0 : R->op == XB_MAXU ? -1 : R->op == XB_MINS ? (int64_t)1 << (ew - 1)
                              : ((int64_t)1 << (ew - 1)) - 1;
                    if (f) {
                        xw_setbc(p->tmp2, f, ew, 128);
                        xe(0, 1, 1, 0, 0xef, a, a, p->tmp2, 0, 0);
                    }
                    if (ew == 8) {
                        xe(0, 1, 1, 0, 0x71, 2, t, a, 0, 0); g(8);          /* vpsrlw $8 */
                        xe(0, 1, 1, 0, 0xda, a, a, t, 0, 0);                /* vpminub */
                    }
                    xv_rr(0, 1, 2, 0, 0x41, a, -1, a);                      /* vphminposuw */
                    if (f)
                        xe(0, 1, 1, 0, 0xef, a, a, p->tmp2, 0, 0);
                    break;
                }
                xw_upper(n, t, a);
                xw_rop(R, R->op, n > 256 ? 1 : 0, a, a, t, 0, p->nkreg + 1);
            }
        if (R->fl) {
            resr[k] = XL_X + a;
            continue;
        }
        if (R->op == IR_MUL && R->kind == XR_BIN) {
            /* (its start is in a general register) */
            r = gr[R->aux];
            xe(0, 1, 1, ew == 64, 0x7e, a, -1, 2, 0, 0);
            xs_rr(0, 0xaf0f, 2, ew == 64, r, 2);        /* imul %rdx, %start */
            resr[k] = r;
        } else {
            for (r = 0; r < 12 && ((used >> r & 1) || (r > 1 && r < 6)); r++)
                ;
            if (r == 12)
                pecc_internal_error("xw_lower: no register for a result");
            used |= 1 << r, resr[k] = r;
            xe(0, 1, 1, ew == 64 && R->rw == 64, 0x7e, a, -1, r, 0, 0);     /* vmovd/q %a, %r */
        }
        if (ew < 32) {  /* movzbl, movzwl; movsbl, movswl */
            xs_rr(0, ew == 8 ? (R->sx ? 0xbe0f : 0xb60f) : R->sx ? 0xbf0f : 0xb70f, 2,
                  ew == 8 || (R->sx && R->rw == 64), r, r);
            if (ew == 8 && R->sx && R->rw == 32)
                xs_rr(0, 0x89, 1, 0, r, r);         /* (32 bits: the others 0) */
        } else if (ew == 32 && R->rw == 64 && R->sx)
            xs_rr(0, 0x63, 1, 1, r, r);                 /* movslq */
    }
    if (VB > 128) {
        g(0xc5); g(0xf8); g(0x77);                      /* vzeroupper */
    }
    for (k = 0; k < p->nsave; k++)
        xe(0, 1, 1, 1, 0x7e, 31 - k, -1, xw_gp[6 + k], 0, 0);
    nm = 0;
    for (j = f->v[in->dst].idx + 1; j < bl->nins && (bl->ins[j].op == IR_NOP
                                   || (bl->ins[j].op == IR_CALLRES && bl->ins[j].a == in->dst)); j++) {
        if (bl->ins[j].op == IR_NOP)
            continue;
        m[nm].s = resr[bl->ins[j].imm - 1];
        m[nm++].d = xs_loc(W, bl->ins[j].dst);
    }
    xs_pmove(W, m, nm);
#undef XW_REC
#undef XW_PAD
}

/* ---- the loop ---- */

/* the target has what this file's code needs */
static int xw_on(void)
{
    vec_isa_t need = ISA_AVX512F | ISA_AVX512BW | ISA_AVX512DQ | ISA_AVX512VL | ISA_BMI2;
    return (vec_isa & need) == need;
}

/* (xv_minmax's operand v, compared in w bits, in lanes: the narrowest its
   values fit; mmop: the comparison's XB_ operation) */
static int xw_mmval(XWA *A, int v, int w, int fl)
{
    int u, s, m, o, e;
    A->mmew = w, A->mmsx = 0;
    if (fl)
        return xw_fval(A, v, w);
    xw_rng(A, v, w, &u, &s);
    for (m = 8; m < w; m *= 2)
        if ((u <= m || s <= m) && (o = xw_try(A, v, m)) >= 0) {
            A->mmew = m, A->mmsx = u > m;
            return o;
        }
    e = xw_val(A, v, w);
    return e;
}

/* ops of the block before the loop, done now where constant */
static int xw_ek(IRFunc *f, int b, int64_t v, int orig)
{
    IRIns in;
    memset(&in, 0, sizeof in);
    in.op = IR_CONST, in.t = IRT_I64, in.imm = v, in.orig = orig;
    return ir_emit(f, b, &in);
}

static int xw_e(IRFunc *f, int b, int op, int w, int x, int y, int cc, int orig)
{
    IRIns in;
    int64_t p = 0, q = 0, r = 0;
    int kp = ir_constv(f, x, &p), kq = y ? ir_constv(f, y, &q) : 1, ok = 1;
    if (kp && kq) {
        uint64_t up = p, uq = q;
        if (op == IR_SEXT)
            r = (int32_t)p;
        else if (op == IR_ZEXT)
            r = (uint32_t)p;
        else if (w != 64)
            ok = 0;
        else if (op == IR_ADD)
            r = up + uq;
        else if (op == IR_SUB)
            r = up - uq;
        else if (op == IR_MUL)
            r = up * uq;
        else if (op == IR_AND)
            r = p & q;
        else if (op == IR_OR)
            r = p | q;
        else if (op == IR_ICMP)
            r = cc == IRC_EQ ? p == q : cc == IRC_NE ? p != q : cc == IRC_SLT ? p < q : cc == IRC_SLE ? p <= q
              : cc == IRC_SGT ? p > q : cc == IRC_SGE ? p >= q : cc == IRC_ULT ? up < uq : cc == IRC_ULE ? up <= uq
              : cc == IRC_UGT ? up > uq : up >= uq;
        else
            ok = 0;
        if (ok)
            return xw_ek(f, b, r, orig);
    }
    if (kq && y && !q && w == 64 && (op == IR_ADD || op == IR_SUB))
        return x;
    if (kp && !p && w == 64 && op == IR_ADD)
        return y;
    if (kq && y && w == 64 && op == IR_MUL && q == 1)
        return x;
    memset(&in, 0, sizeof in);
    in.op = op, in.w = w, in.t = IRT_I64, in.a = x, in.b = y, in.cc = cc, in.orig = orig;
    return ir_emit(f, b, &in);
}

/* c ? x : y */
static int xw_esel(IRFunc *f, int b, int c, int x, int y, int orig)
{
    IRIns in;
    int64_t k;
    if (ir_constv(f, c, &k))
        return k ? x : y;
    if (ir_res(f, x) == ir_res(f, y))
        return x;
    memset(&in, 0, sizeof in);
    in.op = IR_SELECT, in.w = 64, in.t = IRT_I64, in.a = c, in.b = x, in.c = y, in.orig = orig;
    return ir_emit(f, b, &in);
}

/* the sum of base B's terms */
static int xw_ebase(IRFunc *f, int vb, XWAddr *B, int orig)
{
    int k, s = 0, t;
    for (k = 0; k < B->n; k++) {
        t = B->t[k].v;
        if (B->t[k].ext)
            t = xw_e(f, vb, IR_SEXT, 32, t, 0, 0, orig);
        if (B->t[k].mult != 1)
            t = xw_e(f, vb, IR_MUL, 64, t, xw_ek(f, vb, B->t[k].mult, orig), 0, orig);
        s = s ? xw_e(f, vb, IR_ADD, 64, s, t, 0, orig) : t;
    }
    return s;
}

/* rbp + disp + (idx ? idx * scale : 0) */
static int xw_efp(IRFunc *f, int vb, int64_t disp, int idx, int scale, int orig)
{
    IRIns in;
    int64_t c;
    memset(&in, 0, sizeof in);
    in.op = IR_ADDR, in.w = 64, in.t = IRT_I64, in.orig = orig;
    in.m.kind = IRA_FP, in.m.disp = disp;
    if (idx && ir_constv(f, idx, &c))
        in.m.disp += c * scale;
    else if (idx)
        in.m.index = idx, in.m.scale = scale;
    return ir_emit(f, vb, &in);
}

/* access ac's address where the counter is 0, less *rem */
static int xw_eacc(XWA *A, int vb, XWAcc *ac, int x0, int64_t *rem, int orig)
{
    IRFunc *f = A->f;
    XWAddr *B = &A->base[ac->base];
    int64_t cf = ac->a.coef;
    *rem = 0;
    if (!B->fp) {
        *rem = ac->a.disp;
        if (!A->baseval[ac->base])
            A->baseval[ac->base] = xw_ebase(f, vb, B, orig);
        return A->baseval[ac->base];
    }
    return xw_e(f, vb, IR_SUB, 64, xw_efp(f, vb, ac->a.disp, x0, (int)cf, orig),
                xw_e(f, vb, IR_MUL, 64, x0, xw_ek(f, vb, cf, orig), 0, orig), 0, orig);
}

/* whether the address of something in the frame is made in f */
static int xw_fptaken(IRFunc *f)
{
    int i, j;
    for (i = 0; i < f->nblocks; i++)
        for (j = 0; j < f->b[i].nins; j++)
            if (f->b[i].ins[j].op == IR_ADDR && (f->b[i].ins[j].m.kind == IRA_FP || f->b[i].ins[j].m.kind == IRA_SP))
                return 1;
    return 0;
}

/* the variable an address is in: base's one term an IR_ADDR of a symbol;
   0 not known */
static int xw_symof(XWA *A, int b, int64_t *add)
{
    XWAddr *B = &A->base[b];
    IRIns *d;
    if (B->fp || B->n != 1 || B->t[0].mult != 1 || B->t[0].ext || !(d = ir_def(A->f, B->t[0].v))
        || d->op != IR_ADDR || d->m.kind != IRA_SYM || d->m.index)
        return 0;
    *add = d->m.rel.addend + d->m.disp;
    return d->m.rel.type << 24 ^ d->m.rel.sym;
}

/* accesses P and Q (P first in the body, one a store) with L lanes a
   round: 1 never in each other's way; 0 by what holds at run time; -1
   they are (*mx: with fewer lanes, at most so many, they are not). *lo,
   *hi: Q's address less P's between them (neither) is the way; *lo >= *hi:
   their ranges have to be apart */
static int xw_meet(XWA *A, XWAcc *P, XWAcc *Q, int L, int64_t *lo, int64_t *hi, int *mx)
{
    int64_t dir = A->p->down ? -1 : 1, s = P->a.coef * dir, szp = P->in->w / 8, szq = Q->in->w / 8, D, ap = 0, aq = 0;
    int same = P->base == Q->base, sp, sq;
    XWAddr *bp = &A->base[P->base], *bq = &A->base[Q->base];
    *lo = *hi = 0;
    if (!same) {
        if (A->f->borrows && ir_borrow_apart(A->f, P->in, Q->in))
            return 1;
        sp = xw_symof(A, P->base, &ap), sq = xw_symof(A, Q->base, &aq);
        if (sp && sq && sp != sq)
            return 1;
        if (sp && sq)
            same = 1;
        else if ((bp->fp && !bp->n && sq) || (bq->fp && !bq->n && sp))
            return 1;
        else if (bp->fp != bq->fp) {
            if (A->taken < 0)
                A->taken = xw_fptaken(A->f);
            if (!A->taken)
                return 1;
        }
    }
    if (P->a.cp || Q->a.cp)
        return 0;
    if (P->a.coef == Q->a.coef) {
        if (s > 0)
            *lo = s - szq, *hi = (L - 1) * s + szp;
        else
            *lo = (L - 1) * s - szq, *hi = s + szp;
        if (!same)
            return 0;
        D = Q->a.disp + aq - P->a.disp - ap;
        if (D <= *lo || D >= *hi)
            return 1;
        /* (the most lanes: the round L - 1 later not reached) */
        D = s > 0 ? (D - szp) / s + 1 : (D + szq) / s + 1;
        *mx = D < 1 ? 1 : (int)D;
        return -1;
    }
    *mx = 1;
    return same ? -1 : 0;
}

/* every read outside the loop (blocks below nb) of a value with map[] set
   made one of map's value; with map NULL: whether what the header computes
   (but constants, marked in cst) is read there */
static int xw_outreads(XWA *A, int nb, const int *map, char *cst)
{
    IRFunc *f = A->f;
    int i, j, k, e, bad = 0;
#define XW_RD(x) do { int v_ = (x) ? ir_res(f, x) : 0; int64_t c_; \
    if (!v_) \
        ; \
    else if (map) { \
        if (map[v_]) \
            (x) = map[v_]; \
    } else if (f->v[v_].block == A->h && !f->v[v_].kind) { \
        if (ir_constv(f, v_, &c_)) \
            cst[v_] = 1; \
        else \
            bad = 1; \
    } } while (0)
    for (i = 0; i < nb; i++) {
        IRBlock *b = &f->b[i];
        if (i == A->h && !map)
            /* (what the way out hands on: a constant the next loop starts at) */
            for (e = 0; e < 2; e++)
                for (j = 0; j < b->succ[e].nargs && !A->in[b->succ[e].to]; j++)
                    XW_RD(b->succ[e].args[j]);
        if (i == A->h || A->in[i])
            continue;
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j];
            if (in->op == IR_NOP)
                continue;
            XW_RD(in->a);
            XW_RD(in->b);
            XW_RD(in->c);
            if (in->m.kind == IRA_VAL)
                XW_RD(in->m.base);
            XW_RD(in->m.index);
            for (k = 0; k < in->naux; k++)
                XW_RD(in->aux[k]);
        }
        if (b->term == IRT_CBR)
            XW_RD(b->cond);
        for (j = 0; j < b->nret; j++)
            XW_RD(b->ret[j]);
        for (e = 0; e < (b->term == IRT_CBR ? 2 : b->term == IRT_BR ? 1 : 0); e++)
            for (j = 0; j < b->succ[e].nargs; j++)
                XW_RD(b->succ[e].args[j]);
    }
    return bad;
#undef XW_RD
}

/* instruction in to the end of block b, its value with it */
static void xw_moveins(IRFunc *f, IRIns *in, int b)
{
    IRBlock *B = &f->b[b];
    IR_GROW(B->ins, B->nins, B->ains);
    B->ins[B->nins] = *in;
    if (in->dst)
        f->v[in->dst].block = b, f->v[in->dst].idx = B->nins;
    B->nins++;
    memset(in, 0, sizeof *in);
    in->op = IR_NOP, in->orig = B->ins[B->nins - 1].orig;
}

/* The 32-bit halves of 64-bit elements loaded (an array of pairs, every
   other int): places taken from the register by a constant index in place
   of a shift and vpmovqd (Zen 5: two operations each). 1: the rest of the
   loop is plain 32-bit lanes, two registers a round then fill one of
   them by one vpermt2d (rounds of two registers are made for this alone:
   not for elements kept, sums in order, halves of rounds, loops that go
   down, narrower lanes). -1: no room */
static int xw_pairs(XWA *A)
{
    XWProg *p = A->p;
    int k, j, n = 0, all = 1, nops = p->nops;
    for (k = 0; k < nops; k++) {
        XWOp *o = &p->op[k], *s;
        int odd = 0;
        if (o->kind != XZ_TRUNC || o->sw != 64 || o->ew != 32 || o->inv || o->k >= 0 || o->c >= 0)
            continue;
        s = &p->op[o->a];
        if (s->kind == XZ_SHI && s->ew == 64 && s->imm == 32 && s->k < 0 && (s->op == IR_LSHR || s->op == IR_ASHR))
            odd = 1, s = &p->op[s->a];
        if (s->kind != XZ_LOAD || s->nw != 64 || s->inv)
            continue;
        if ((j = xw_kvec(A, odd ? XK_ODDS : XK_EVENS, 32)) < 0)
            return -1;
        p->op[j].inv = 1;
        o = &p->op[k];
        if (odd)
            o->a = p->op[o->a].a;
        o->c = j, n++;
    }
    if (!n)
        return 0;
    /* (the shifts nobody reads any more) */
    for (k = 0; k < nops; k++) {
        XWOp *o = &p->op[k];
        if (o->kind == XZ_SHI && o->ew == 64 && o->imm == 32) {
            int used = 0;
            for (j = 0; j < nops; j++) {
                XWOp *q = &p->op[j];
                used |= q->kind && (q->a == k || q->b == k || q->c == k || q->k == k);
            }
            for (j = 0; j < p->nred; j++) {
                int t;
                for (t = 0; t < p->red[j].nt; t++)
                    used |= p->red[j].t[t].x == k || p->red[j].t[t].y == k || p->red[j].t[t].m == k;
            }
            if (!used)
                o->kind = XZ_NONE;
        }
    }
    all = !p->rev;
    for (k = 0; k < nops; k++) {
        XWOp *o = &p->op[k];
        switch (o->kind) {
        case XZ_NONE: case XZ_KVEC: case XZ_MBIN:
            break;
        case XZ_LOAD:
            all &= !o->neg && (o->ew == 32 || o->nw == 64) && o->nw >= 32;
            break;
        case XZ_STORE:
            all &= !o->neg && !o->cr && o->ew == 32 && o->nw == 32;
            break;
        case XZ_TRUNC:
            all &= o->c >= 0;
            break;
        case XZ_BCAST: case XZ_BIN: case XZ_SHI: case XZ_CMP: case XZ_FCMP: case XZ_TEST: case XZ_SEL: case XZ_FBIN: case XZ_TERN:
            all &= o->ew == 32;
            break;
        default:
            all = 0;
        }
    }
    for (k = 0; k < p->nred; k++)
        all &= p->red[k].kind == XR_CNT || (p->red[k].kind == XR_BIN && p->red[k].ew == 32 && p->red[k].div == 1);
    /* (a store where the loop loads: xw_loop's halves) */
    for (j = 0; j < A->nacc; j++)
        for (k = 0; k < A->nacc; k++)
            all &= !(A->acc[j].st && !A->acc[k].st && A->acc[j].base == A->acc[k].base);
    return all;
}

static int xw_loop(IRFunc *f, int h)
{
    IRBlock *H = &f->b[h], *B;
    IRIns *c = NULL;
    XWA A;
    XWProg *p = NULL;
    int bi, e, pre, bb = -1, bbe = 0, k, j, q, cc, ia, na, ok = 0, r, form, down = 0, sgn, nb = 0, blk[32], order[32], nchk = 0;
    int *uses = NULL, inc = 0, ex, maxew = 8, ncond = 0, fmm = 0, st = 0, mrgn = 0;
    int cbnd[16], redprm[XW_MAXRED];
    int64_t c64, coff[16], ckv[16];
    char ckon[16];
    XVMM mm[XW_MAXRED];
    XVProg *vp = NULL;
    uint64_t mrg = 0;
    struct { int i, j; } cd[24];
    struct { int64_t lo, hi; int ba, bb; } iv[24];
    struct { int i, j; } cs[24];
    int niv = 0, ncd = 0, ncs = 0, inpl = 0;
    xv_why = xv_vwhy = NULL, xv_whyv = 0;
    memset(&A, 0, sizeof A);
    if (H->term != IRT_CBR)
        return xv_no("shape: the header does not end in a conditional branch (the test at the bottom)");
    if (H->npred != 2)
        return xv_no("shape: the header has other than two ways in (continue, several back edges)");
    if (H->nparam > 64)
        return xv_no("shape: more than 64 header parameters");
    A.f = f, A.h = h, A.taken = -1, A.nv0 = f->nvals;
    A.in = pecc_mallocz(f->nblocks * sizeof *A.in);
    /* the region */
    for (e = 0; e < 2; e++) {
        bi = H->succ[e].to;
        if (bi == h || H->succ[!e].to == h || H->succ[!e].to == bi || H->succ[e].nargs || f->b[bi].npred != 1)
            continue;
        nb = 0, bb = -1, k = 0;
        memset(A.in, 0, f->nblocks * sizeof *A.in);
        blk[nb++] = bi, A.in[bi] = 1;
        for (q = 0; q < nb && !k; q++) {
            int s, ns;
            B = &f->b[blk[q]];
            ns = B->term == IRT_CBR ? 2 : B->term == IRT_BR ? 1 : 0;
            if (!ns || B->ibr)
                k = 1;
            for (s = 0; s < ns && !k; s++) {
                int t = B->succ[s].to;
                if (t == h) {
                    if (bb >= 0)
                        k = 1;
                    bb = blk[q], bbe = s;
                } else if (f->b[t].term == IRT_STOP && ns == 2) {
                    if (B->succ[s].nargs)
                        k = 1;
                } else if (!A.in[t]) {
                    if (nb == 32)
                        k = 1;
                    else
                        blk[nb++] = t, A.in[t] = 1;
                }
            }
        }
        for (q = 0; q < nb && !k; q++)
            for (j = 0; j < f->b[blk[q]].npred; j++) {
                int t = f->b[blk[q]].pred[j];
                if (!(t == h && blk[q] == bi) && !A.in[t])
                    k = 1;
            }
        if (!k && bb >= 0 && !A.in[H->succ[!e].to])
            break;
    }
    if (e == 2) {
        pecc_free(A.in);
        return xv_no(xv_shape_why(f, h));
    }
    ex = !e;
    pre = H->pred[0] == bb ? H->pred[1] : H->pred[0];
    A.p = p = pecc_mallocz(sizeof *p);
    p->v4 = 1;
#define XW_NO(r) do { xv_no(r); goto out; } while (0)
#define XW_NOV(r) do { xv_nov(r); goto out; } while (0)
    if (pre == bb || pre == h || A.in[pre])
        XW_NO("shape: the way into the loop");
    /* in order: each after its predecessors */
    for (k = 0; k < nb; k++)
        A.in[blk[k]] = 0;
    for (A.nb = 0, r = 1; r && A.nb < nb;)
        for (r = 0, q = 0; q < nb; q++) {
            if (A.in[blk[q]])
                continue;
            for (j = 0; j < f->b[blk[q]].npred && (f->b[blk[q]].pred[j] == h || A.in[f->b[blk[q]].pred[j]]); j++)
                ;
            if (j == f->b[blk[q]].npred)
                order[A.nb++] = blk[q], A.in[blk[q]] = A.nb, r = 1;
        }
    for (q = 0; q < nb; q++)
        if (!A.in[blk[q]])
            A.in[blk[q]] = 1, r = 0;
    if (!r)
        XW_NO("shape: a loop in the body");
    A.blk = order;
    /* the header: the comparison alone */
    for (j = 0; j < H->nins; j++) {
        IRIns *in = &H->ins[j];
        if (in->op == IR_NOP || in->op == IR_CONST)
            continue;
        if (in->op != IR_ICMP || c || in->dst != ir_res(f, H->cond)) {
            snprintf(xv_vbuf, sizeof xv_vbuf, "header: more than the loop's comparison in it: %s%s",
                     ir_opname[in->op], in->op == IR_LOAD ? " (a bound read again each round)" : "");
            XW_NO(xv_vbuf);
        }
        c = in;
    }
    if (!c)
        XW_NO("header: its branch is on no comparison made there");
    if (c->w != 32 && c->w != 64)
        XW_NO("header: a comparison of 8 or 16 bits");
    cc = c->cc, ia = ir_res(f, c->a), na = ir_res(f, c->b);
    if (e == 1)
        cc = xn_inv[cc];
    for (k = 0; k < H->nparam && H->param[k] != ia; k++)
        ;
    if (k == H->nparam) {
        for (k = 0; k < H->nparam && H->param[k] != na; k++)
            ;
        if (k == H->nparam)
            XW_NO("counter: the comparison's operand is no header parameter");
        j = ia, ia = na, na = j;
        cc = cc == IRC_SLT ? IRC_SGT : cc == IRC_SGT ? IRC_SLT : cc == IRC_SLE ? IRC_SGE : cc == IRC_SGE ? IRC_SLE
           : cc == IRC_ULT ? IRC_UGT : cc == IRC_UGT ? IRC_ULT : cc == IRC_ULE ? IRC_UGE : cc == IRC_UGE ? IRC_ULE : cc;
    }
    A.i = ia, A.iw = c->w;
    {
        IRIns *sd;
        int64_t sv = 0;
        inc = ir_res(f, f->b[bb].succ[bbe].args[k]);
        sd = ir_def(f, inc);
        if (!sd || (sd->op != IR_ADD && sd->op != IR_SUB) || sd->w != c->w || ir_res(f, sd->a) != ia
            || !ir_constv(f, sd->b, &sv) || xw_outside(&A, inc))
            XW_NO("counter: not stepped by 1 in the body");
        if (sd->w == 32)
            sv = (int32_t)sv;
        if (sd->op == IR_SUB)
            sv = -sv;
        if (sv != 1 && sv != -1)
            XW_NO("counter: not stepped by 1 in the body");
        down = sv < 0;
    }
    form = xv_form(cc, down);
    if (form < 0) {
        snprintf(xv_vbuf, sizeof xv_vbuf, "header: not `on while i < n`: on while %s%s",
                 c->cc < IRC_COUNT ? ir_icc[c->cc] : "?", e == 1 ? " is false" : "");
        XW_NO(xv_vbuf);
    }
    sgn = cc == IRC_SLT || cc == IRC_SLE || cc == IRC_SGT || cc == IRC_SGE;
    if (!xw_outside(&A, na) && !ir_constv(f, na, &c64))
        XW_NO("counter: the bound changes in the loop");
    p->down = down;
    A.zb = pecc_malloc(f->nvals);
    ir_zbits_all(f, A.zb);
    /* the body: loads, stores and values alone */
    for (q = 0; q < A.nb; q++) {
        IRBlock *X = &f->b[order[q]];
        for (j = 0; j < X->nins; j++) {
            IRIns *in = &X->ins[j];
            switch (in->op) {
            case IR_CALL: case IR_CALLRES:
                XW_NO("body: a call");
            case IR_VMASK:
                XW_NO("body: a masked load or store");
            case IR_MEMCPY: case IR_MEMSET:
                XW_NO("body: a memcpy or memset");
            case IR_SPADJ: case IR_SPSET: case IR_VLOOP: case IR_TRAP: case IR_ENTRY:
                XW_NO("body: a stack adjustment, a vector loop or a trap");
            case IR_LOAD: case IR_STORE:
                if (in->vol)
                    XW_NO("body: a volatile access");
                if (A.nacc == XW_MAXACC)
                    XW_NO("body: more loads and stores than XW_MAXACC");
                A.acc[A.nacc].in = in, A.acc[A.nacc].blk = order[q], A.acc[A.nacc].st = in->op == IR_STORE;
                A.acc[A.nacc++].op = -1;
                st |= in->op == IR_STORE;
                break;
            }
        }
        /* a check: xv_loop's, anywhere in the body. While each holds for
           every round before L, no round before L stops */
        if (X->term == IRT_CBR && (f->b[X->succ[0].to].term == IRT_STOP) != (f->b[X->succ[1].to].term == IRT_STOP)) {
            IRIns *d = ir_def(f, ir_res(f, X->cond)), *x;
            int kc, ix, bd;
            int64_t dv = 0, t;
#define XW_CK "check: not idx <u bound, idx the counter plus a constant, bound from outside the loop"
            if (cc != IRC_ULT || form || down)
                XW_NO("check: in a loop whose comparison is not unsigned");
            if (!d || d->op != IR_ICMP || d->w != 64 || nchk == 16)
                XW_NO(XW_CK);
            kc = f->b[X->succ[0].to].term == IRT_STOP ? rr_neg(d->cc) : d->cc;
            if (kc == IRC_ULT)
                ix = ir_res(f, d->a), bd = ir_res(f, d->b);
            else if (kc == IRC_UGT)
                ix = ir_res(f, d->b), bd = ir_res(f, d->a);
            else
                XW_NO(XW_CK);
            if ((x = ir_def(f, ix)) && x->op == IR_ADD && x->w == 64) {
                if (ir_constv(f, x->b, &t))
                    ix = ir_res(f, x->a), dv = t;
                else if (ir_constv(f, x->a, &t))
                    ix = ir_res(f, x->b), dv = t;
            }
            if (c->w == 32) {
                x = ir_def(f, ix);
                if (x && x->op == IR_ZEXT && x->w == 32)
                    ix = ir_res(f, x->a);
                else if (ix != A.i || A.zb[A.i] > 32)
                    XW_NO("check: a 32-bit counter not known zero-extended");
            }
            if (ix != A.i || dv < 0 || dv >= ((int64_t)1 << 30) || f->v[bd].t != IRT_I64)
                XW_NO(XW_CK);
            ckon[nchk] = 0;
            if (!xw_outside(&A, bd)) {
                if (!ir_constv(f, bd, &ckv[nchk]))
                    XW_NO(XW_CK);
                ckon[nchk] = 1;
            }
            cbnd[nchk] = bd, coff[nchk++] = dv;
        }
    }
    /* what is known of the values, the predicates */
    for (k = 0; k < 4; k++)
        A.map[k] = pecc_mallocz(f->nvals * sizeof *A.map[k]);
    for (k = 0; k < 2; k++)
        A.mm[k] = pecc_mallocz(f->nvals * sizeof *A.mm[k]);
    A.u = pecc_mallocz(f->nvals), A.s = pecc_mallocz(f->nvals), A.s6 = pecc_mallocz(f->nvals);
    A.node = pecc_mallocz(A.nb * sizeof *A.node);
    IR_GROW(A.nd, A.nn, A.an);
    memset(&A.nd[0], 0, sizeof A.nd[0]);
    A.nd[0].op = -1, A.nn = 1;
    for (q = 1; q < A.nb; q++) {
        int in[8], n = 0, a, b, s;
        IRBlock *X = &f->b[order[q]];
        for (j = 0; j < X->npred; j++) {
            for (a = 0; a < j && X->pred[a] != X->pred[j]; a++)
                ;
            if (a < j)
                continue;
            B = &f->b[X->pred[j]];
            for (s = 0; s < (B->term == IRT_CBR ? 2 : 1); s++)
                if (B->succ[s].to == order[q]) {
                    if (n == 8)
                        XW_NO("shape: a block reached in more than eight ways");
                    in[n++] = xw_edge(&A, X->pred[j], s);
                }
        }
        /* both ways of one condition: its parent's lanes */
        for (a = 0; a < n; a++)
            for (b = a + 1; b < n; b++) {
                XWNode *x = &A.nd[in[a]], *y = &A.nd[in[b]];
                if (in[a] != in[b] && !(in[a] && in[b] && !x->n && !y->n && x->par == y->par && x->cond == y->cond))
                    continue;
                if (in[a] != in[b])
                    in[a] = x->par;
                in[b] = in[--n];
                a = -1;
                break;
            }
        for (a = 0; a < n; a++)
            if (!in[a])
                in[0] = 0, n = 1;
        if (n > 4)
            XW_NO("shape: a block reached in more than four ways");
        if (n > 1) {
            s = xw_node(&A, 0, 0, 2 + q);   /* (a node of its own) */
            A.nd[s].n = n;
            for (a = 0; a < n; a++)
                A.nd[s].or[a] = in[a];
            in[0] = s;
        }
        A.node[q] = in[0];
    }
    for (k = 0; k < ir_nsimds; k++)
        if (ir_simds[k].sec == cur_text_section && H->start >= ir_simds[k].lo && H->start < ir_simds[k].hi) {
            if (ir_simds[k].scalar)
                XW_NO("the last rounds of the front's vector loop");
            A.fp = 1;
        }
    p->naux = 2;
    /* loads and stores, in order */
    for (k = 0; k < A.nacc; k++)
        xw_addr(&A, &A.acc[k]);
    for (k = 0; k < A.nacc; k++) {
        xv_vwhy = NULL;
        if (A.acc[k].st) {
            if (xw_store(&A, &A.acc[k]) < 0)
                XW_NOV("a store");
        } else if (xw_load(&A, &A.acc[k]) < 0)
            A.acc[k].why = xv_vwhy;
    }
    /* the parameters: the reductions */
    uses = pecc_mallocz(f->nvals * sizeof *uses);
    for (q = -1; q < A.nb; q++) {
        IRBlock *x = &f->b[q < 0 ? h : order[q]];
        for (j = 0; j < x->nins; j++) {
            IRIns *in = &x->ins[j];
            if (in->op == IR_NOP)
                continue;
            ir_use(f, uses, in->a);
            ir_use(f, uses, in->b);
            ir_use(f, uses, in->c);
            if (in->m.kind == IRA_VAL)
                ir_use(f, uses, in->m.base);
            ir_use(f, uses, in->m.index);
        }
        if (x->term == IRT_CBR)
            ir_use(f, uses, x->cond);
        for (e = 0; e < (x->term == IRT_CBR ? 2 : x->term == IRT_BR ? 1 : 0); e++)
            if (x->succ[e].to == h || A.in[x->succ[e].to])
                for (j = 0; j < x->succ[e].nargs; j++)
                    ir_use(f, uses, x->succ[e].args[j]);
    }
    vp = pecc_mallocz(sizeof *vp);
    A.xva.f = f, A.xva.p = vp, A.xva.w4 = &A, A.xva.h = h;
    {
        IRBlock *P = &f->b[pre];
        IREdge *pe = &P->succ[P->term == IRT_CBR && P->succ[1].to == h];
        for (k = 0; k < H->nparam; k++) {
            int prm = H->param[k], arg = ir_res(f, f->b[bb].succ[bbe].args[k]), start = ir_res(f, pe->args[k]);
            IRIns *d = ir_def(f, arg);
            XWRed *R = &p->red[p->nred];
            int64_t v;
            if (prm == A.i)
                continue;
            if (xv_merge(f, prm, h, order, A.nb, uses)) {
                mrg |= (uint64_t)1 << k, mrgn++;
                continue;
            }
            if (p->nred == XW_MAXRED)
                XW_NO("reductions: more than XW_MAXRED");
            for (r = 0; r < A.ncp && A.cp[r].prm != prm; r++)
                ;
            if (r < A.ncp) {
                /* what a compress store goes by: counted */
                memset(R, 0, sizeof *R);
                R->kind = XR_CNT, R->op = IR_ADD, R->ew = R->rw = A.cp[r].w, R->div = 1, R->nt = 1, R->step = A.cp[r].step;
                R->t[0].x = R->t[0].y = -1, R->t[0].m = xw_nodeop(&A, A.cp[r].node);
                if (p->naux == XW_MAXAUX)
                    XW_NO("more loop invariants than XW_MAXAUX");
                A.aux[p->naux] = start, A.auxb[p->naux] = A.cp[r].sx ? 1000 : 0, p->auxk[p->naux] = 3, R->aux = p->naux++;
                A.cp[r].red = p->nred;
                redprm[p->nred++] = k;
                continue;
            }
            r = 0;
            if (d && d->op == IR_SELECT && A.in[f->v[arg].block] && uses[arg] == 1) {
                vp->nred = 0;
                r = xv_minmax(&A.xva, d, prm, uses, &A.zb1, &mm[p->nred]);
                if (r < 0)
                    goto out;
            }
            if (r) {
                IRIns *cmp = ir_def(f, ir_res(f, d->a));
                memset(R, 0, sizeof *R);
                R->kind = XR_MM, R->op = vp->rop[0], R->ew = A.mmew, R->rw = cmp->w, R->div = 1, R->rmm = vp->rmm[0], R->nt = 1;
                R->t[0].x = vp->rsrc[0], R->t[0].y = R->t[0].m = -1;
                R->sx = A.mmsx, R->aux = -1;
                if (R->rmm < 2 && !R->sx && R->ew < R->rw)
                    R->op = R->op == XB_MINS ? XB_MINU : R->op == XB_MAXS ? XB_MAXU : R->op;
                fmm |= R->rmm >= 2;
            } else {
                if (!xw_redn(&A, prm, arg, start, uses, A.fp))
                    goto out;
                /* (its start: in a general register, a vector one, or made) */
                R->aux = -1;
                if (R->kind != XR_CNT && R->op != IR_MUL && ir_constv(f, start, &v))
                    R->imm = R->rw == 32 ? (int64_t)(uint32_t)v : v;
                else if (p->naux == XW_MAXAUX)
                    XW_NO("more loop invariants than XW_MAXAUX");
                else
                    A.aux[p->naux] = start, A.auxb[p->naux] = 0, p->auxk[p->naux] = R->kind == XR_CNT || (R->op == IR_MUL && !R->fl) ? 3 : 4,
                    R->aux = p->naux++;
            }
            redprm[p->nred++] = k;
        }
    }
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XZ_STORE && p->op[k].cr)
            p->op[k].cr = 1 + A.cp[p->op[k].cr - 1].red;
    if (fmm && st)
        XW_NO("a floating minimum or maximum beside a store (the scalar loop may run the range again)");
    if (!p->nred && !st)
        XW_NO("body: no store and no reduction");
    xw_combine(p);
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k];
        if (o->kind && !o->mask && o->ew > maxew)
            maxew = o->ew;
        if (o->kind && o->sw > maxew && o->kind != XZ_SHI)
            maxew = o->sw;
        if (o->kind == XZ_BCAST || o->kind == XZ_KVEC)
            o->inv = 1;
        /* (a comparison's lanes) */
        if ((o->kind == XZ_CMP || o->kind == XZ_FCMP || o->kind == XZ_TEST) && o->ew > maxew)
            maxew = o->ew;
    }
    for (k = 0; k < p->nred; k++) {
        XWRed *R = &p->red[k];
        if (R->kind != XR_CNT)
            maxew = xw_max(maxew, R->ew / R->div);
    }
    /* (which way the lanes run) */
    {
        int fw = 0, bw = 0, ord = 0;
        for (k = 0; k < p->nops; k++) {
            XWOp *o = &p->op[k];
            if (o->kind == XZ_IV)
                ord = 1, p->x = 1;
            if (o->kind != XZ_LOAD && o->kind != XZ_STORE)
                continue;
            if (o->cr) {
                ord = 1;
                continue;
            }
            if (o->nx)
                p->nx = 1;
            else
                p->x = 1;
            if (o->nx == down)
                fw = 1;
            else
                bw = 1;
        }
        for (k = 0; k < p->nred; k++)
            ord |= p->red[k].kind == XR_ORD;
        p->rev = bw && !fw && !ord;
        for (k = 0; k < p->nops && bw && !p->rev; k++) {
            XWOp *o = &p->op[k];
            if ((o->kind == XZ_LOAD || o->kind == XZ_STORE) && !o->cr && o->nx != down) {
                if (o->bm || o->S * 8 != o->nw)
                    XW_NO("a load with gaps against the loop's direction");
                if ((j = xw_kvec(&A, XK_REV, o->ew)) < 0)
                    XW_NOV("a reversed access");
                p->op[j].inv = 1;
                p->op[k].neg = 1, p->op[k].c = j;
            }
        }
    }
    /* (divisions and square roots are no faster in 512 bits than in two
       of 256, on Zen 5 a tenth slower; a floating sum in the source's
       order takes an addition after the other in any width, and leaves the
       fewer rounds to the loop as it was) */
    p->VB = 512;
    for (k = 0; k < p->nops; k++)
        if (p->op[k].kind == XZ_FBIN && (p->op[k].op == IR_FDIV || p->op[k].op == IR_FSQRT))
            p->VB = 256;
    for (k = 0; k < p->nred; k++)
        if (p->red[k].kind == XR_ORD && p->red[k].t[0].m < 0)
            p->VB = 256;
    if (pecc_state->vec_width)
        p->VB = pecc_state->vec_width;
    p->U = 1;
    if ((r = xw_pairs(&A)) < 0)
        XW_NOV("pairs");
    if (r)
        p->U = 2;
    /* accesses in each other's way */
    for (;;) {
        int mx = 1 << 20;
        p->L1 = p->VB / maxew;
        ncd = niv = ncs = 0, ok = 1;
        for (j = 1; j < A.nacc && ok; j++)
            for (k = 0; k < j && ok; k++) {
                XWAcc *P = &A.acc[k], *Q = &A.acc[j];
                int64_t lo, hi;
                int m = 1 << 20, t;
                if ((!P->st && !Q->st) || P->op < 0 || Q->op < 0 || !p->op[P->op].kind || !p->op[Q->op].kind)
                    continue;
                r = xw_meet(&A, P, Q, p->U * p->L1, &lo, &hi, &m);
                if (r > 0)
                    continue;
                if (P->a.cp || Q->a.cp) {
                    if (ncs < 24)
                        cs[ncs].i = k, cs[ncs++].j = j;
                    else
                        ok = 0;
                    continue;
                }
                if (r < 0) {
                    mx = xw_min(mx, m);
                    continue;
                }
                if (lo < hi && !A.base[P->base].fp && !A.base[Q->base].fp) {
                    /* Q's base less P's: neither between */
                    int ba = P->base, bb2 = Q->base;
                    lo -= Q->a.disp - P->a.disp, hi -= Q->a.disp - P->a.disp;
                    if (ba > bb2) {
                        int64_t x = lo;
                        lo = -hi, hi = -x;
                        ba = Q->base, bb2 = P->base;
                    }
                    for (t = 0; t < niv; t++)
                        if (iv[t].ba == ba && iv[t].bb == bb2 && lo < iv[t].hi && iv[t].lo < hi) {
                            iv[t].lo = lo < iv[t].lo ? lo : iv[t].lo, iv[t].hi = hi > iv[t].hi ? hi : iv[t].hi;
                            break;
                        }
                    if (t < niv)
                        continue;
                    if (niv < 24)
                        iv[niv].lo = lo, iv[niv].hi = hi, iv[niv].ba = ba, iv[niv++].bb = bb2;
                    else
                        ok = 0;
                } else if (ncd < 24)
                    cd[ncd].i = k, cd[ncd++].j = j;
                else
                    ok = 0;
            }
        if (!ok || niv + ncd + ncs > 10) {
            ok = 0;
            XW_NO("more than 10 pairs of arrays to compare at run time");
        }
        ok = 0;
        if (mx >= p->U * p->L1)
            break;
        if (p->U > 1)
            p->U = 1;
        else if (p->VB > 128 && (p->VB / 2) / maxew >= 2)
            p->VB /= 2;
        else
            XW_NO("a store its loads reach a few rounds later (a recurrence through memory)");
    }
    if (p->L1 < 2)
        XW_NO("fewer than two lanes");
    for (k = 0; k < ncd; k++)
        for (j = 0; j < 2; j++) {
            XWAcc *x = &A.acc[j ? cd[k].j : cd[k].i];
            XWAddr *b = &A.base[x->base];
            if (b->fp && (b->n || x->a.coef < 0))
                XW_NO("an array of the frame compared with another at run time");
        }
    for (k = 0; k < ncs; k++)
        for (j = 0; j < 2; j++)
            if (A.base[A.acc[j ? cs[k].j : cs[k].i].base].fp)
                XW_NO("an array of the frame compared with another at run time");
    for (k = 0; k < p->nops; k++) {
        XWOp *o = &p->op[k];
        if ((o->kind == XZ_CMP || o->kind == XZ_FCMP || o->kind == XZ_TEST) && p->U * p->L1 * o->ew < 128)
            p->kall = 1;
    }
    for (k = 0; k < p->nred; k++) {
        if (p->U * p->L1 < (p->red[k].kind == XR_SAD ? 8 : p->red[k].kind == XR_DPB ? 4 : 0))
            p->kall = 1;
    }
    /* (auxiliaries nothing reads any more) */
    {
        int map[XW_MAXAUX], n = 2, used;
        for (k = 2; k < p->naux; k++) {
            for (used = 0, j = 0; j < p->nops; j++)
                used |= p->op[j].kind && (p->op[j].kind == XZ_BCAST || p->op[j].kind == XZ_LOAD || p->op[j].kind == XZ_STORE)
                    && p->op[j].arg == k;
            for (j = 0; j < p->nred; j++)
                used |= p->red[j].aux == k;
            map[k] = used ? n : -1;
            if (used)
                A.aux[n] = A.aux[k], A.auxb[n] = A.auxb[k], p->auxk[n++] = p->auxk[k];
        }
        for (j = 0; j < p->nops; j++)
            if (p->op[j].arg >= 2)
                p->op[j].arg = map[p->op[j].arg];
        for (j = 0; j < p->nred; j++)
            if (p->red[j].aux >= 2)
                p->red[j].aux = map[p->red[j].aux];
        p->naux = n;
        for (n = p->nx, used = 0, k = 2; k < p->naux; k++)
            n += p->auxk[k] == 1 || p->auxk[k] == 3, used += p->auxk[k] == 3;
        if (n > (int)sizeof xw_gp || used + (p->nred) > 6 + 2)
            XW_NO("more invariants and reductions than general registers");
        p->nsave = n > 6 ? n - 6 : 0;
    }
    /* (a register of memory at least, in the last rounds of L1 lanes too) */
    xw_folds(p, (128 + p->L1 - 1) / p->L1);
    /* the rounds left: under a mask; but a loop that stores where it loads
       (d[i] += ...), often run again over the same few elements, in
       halves: no load takes a masked store's bytes before they are in the
       cache (Zen 5: 40 cycles) */
    if (p->L1 <= 16 && !p->nred && !p->rev && !p->kall) {
        for (k = 0; k < A.nacc && !p->halves; k++)
            for (j = 0; j < A.nacc; j++)
                if (A.acc[j].st && !A.acc[k].st && A.acc[k].op >= 0 && p->op[A.acc[k].op].kind && A.acc[j].base == A.acc[k].base
                    && A.acc[j].a.coef == A.acc[k].a.coef && A.acc[j].a.disp == A.acc[k].a.disp)
                    p->halves = 1;
        for (j = k = 0; k < p->nops; k++) {
            XWOp *o = &p->op[k];
            if (o->kind && !o->inv && ++j > 10)
                p->halves = 0;  /* (its code four times or more) */
            if (o->kind && (o->mask || o->k >= 0 || o->bm || o->neg || (o->kind == XZ_FBIN && (o->op == IR_FDIV || o->op == IR_FSQRT))))
                p->halves = 0;
        }
    }
    if (!xw_alloc(p))
        XW_NO("more values at once than vector or mask registers");
    if (!pecc_opt(pecc_state, OPTI_IRVECTOR))
        XW_NO("-fopt-limit");
    /* the block before the loop */
    {
        int vb = ir_block(f, H->start), orig, i0, nv, s0, X, R, cond = 0, sx, call, bad = 0, pei, full, few = 0, split = 0, b0 = 0, b1 = -1, few0 = 0, cut, onb = f->nblocks - 1;
        char *cst = NULL;
        int res[XW_MAXRED], *args, *aux;
        IRBlock *P, *V;
        IREdge *pe;
        IRIns vl = { 0 };
        int64_t kr;
        H = &f->b[h], P = &f->b[pre];
        pei = P->term == IRT_CBR && P->succ[1].to == h;
        pe = &P->succ[pei];
        orig = H->term_orig;
        for (k = 0; H->param[k] != A.i; k++)
            ;
        i0 = ir_res(f, pe->args[k]);
        nv = xw_outside(&A, na) ? na : xw_ek(f, vb, c64, orig);
#define E(op, w, x, y, cc) xw_e(f, vb, op, w, x, y, cc, orig)
#define K(v) xw_ek(f, vb, v, orig)
#define COND(v) (cond = cond ? E(IR_AND, 64, cond, v, 0) : (v), ncond++)
        /* s0, nv: the start and the bound, of 64 bits; R the rounds */
        sx = sgn ? IR_SEXT : IR_ZEXT;
        s0 = i0;
        if (form == 2) {
            R = E(IR_SUB, A.iw, down ? i0 : nv, down ? nv : i0, 0);
            if (A.iw == 32 && ir_constv(f, i0, &kr) && !down && !(int32_t)kr)
                R = E(IR_ZEXT, 32, nv, 0, 0);
            else if (A.iw == 32 && ir_constv(f, i0, &c64) && ir_constv(f, nv, &kr))
                R = K((uint32_t)(down ? c64 - kr : kr - c64));
        } else {
            int d, t;
            if (A.iw == 32) {
                s0 = !sgn && A.zb[i0] <= 32 ? i0 : E(sx, 32, i0, 0, 0);
                nv = !sgn && xw_outside(&A, na) && A.zb[nv] <= 32 ? nv : E(sx, 32, nv, 0, 0);
            }
            for (k = 0; k < nchk; k++) {
                /* (the least of the bound and the checks') */
                int bd = ckon[k] ? K(ckv[k]) : cbnd[k];
                if (coff[k]) {
                    int kd = K(coff[k]);
                    bd = xw_esel(f, vb, E(IR_ICMP, 64, bd, kd, IRC_UGE), E(IR_SUB, 64, bd, kd, 0), K(0), orig);
                }
                nv = xw_esel(f, vb, E(IR_ICMP, 64, bd, nv, IRC_ULT), bd, nv, orig);
            }
            d = down ? E(IR_SUB, 64, s0, nv, 0) : E(IR_SUB, 64, nv, s0, 0);
            if (form)
                d = E(IR_ADD, 64, d, K(1), 0);
            if (!sgn && !down && ir_constv(f, s0, &kr) && !kr)
                t = 0;      /* (0 is below or at every bound) */
            else
                t = E(IR_ICMP, 64, s0, nv, down ? (form ? (sgn ? IRC_SGE : IRC_UGE) : sgn ? IRC_SGT : IRC_UGT)
                                          : form ? (sgn ? IRC_SLE : IRC_ULE) : sgn ? IRC_SLT : IRC_ULT);
            R = t ? xw_esel(f, vb, t, d, K(0), orig) : d;
        }
        /* the counter as an index: X; its extension the same as its low
           bits' over the rounds */
        X = A.iw == 64 ? i0 : A.needs ? (sgn && form != 2 ? s0 : E(IR_SEXT, 32, i0, 0, 0))
          : !sgn && form != 2 ? s0 : E(IR_ZEXT, 32, i0, 0, 0);
        if (A.iw == 32 && (A.needs || A.needz)) {
            int in0 = ir_constv(f, i0, &kr), t;
            if (A.needs && !(sgn && form != 2)) {
                /* (signed: R <= the rounds to the end of its values) */
                t = down ? E(IR_ADD, 64, X, K((int64_t)1 + (int64_t)INT32_MAX + 1), 0)
                         : E(IR_SUB, 64, K((int64_t)INT32_MAX + 1), X, 0);
                COND(E(IR_ICMP, 64, R, t, IRC_ULE));
            }
            if (A.needz && !(!sgn && form != 2)) {
                int z = E(IR_ZEXT, 32, i0, 0, 0);
                t = down ? E(IR_ADD, 64, z, K(1), 0) : E(IR_SUB, 64, K((int64_t)1 << 32), z, 0);
                if (!(sgn && !down && in0 && (int32_t)kr >= 0))
                    COND(E(IR_ICMP, 64, R, t, IRC_ULE));
            }
            if (A.needs && A.needz && !(in0 && (int32_t)kr >= 0))
                COND(E(IR_ICMP, 64, E(IR_SEXT, 32, i0, 0, 0), K(0), IRC_SGE));
        }
        cut = f->b[vb].nins;
        for (k = 0; k < niv; k++) {
            int d;
            XWAcc a1, a2;
            int64_t rem;
            a1.base = iv[k].ba, a2.base = iv[k].bb, a1.a.disp = a2.a.disp = 0;
            a1.a.coef = a2.a.coef = 1;
            d = xw_eacc(&A, vb, &a2, X, &rem, orig);
            d = E(IR_SUB, 64, d, xw_eacc(&A, vb, &a1, X, &rem, orig), 0);
            d = E(IR_ADD, 64, d, K(-iv[k].lo - 1), 0);
            COND(E(IR_ICMP, 64, d, K(iv[k].hi - iv[k].lo - 1), IRC_UGE));
        }
        for (k = 0; k < ncd; k++) {
            XWAcc *x[2] = { &A.acc[cd[k].i], &A.acc[cd[k].j] };
            int v[2], lo[2], hi[2];
            int64_t rem[2], l, u;
            int m;
            v[0] = xw_eacc(&A, vb, x[0], X, &rem[0], orig), v[1] = xw_eacc(&A, vb, x[1], X, &rem[1], orig);
            if (x[0]->a.coef == x[1]->a.coef) {
                int d;
                xw_meet(&A, x[0], x[1], p->U * p->L1, &l, &u, &m);
                l -= rem[1] - rem[0], u -= rem[1] - rem[0];
                d = E(IR_ADD, 64, E(IR_SUB, 64, v[1], v[0], 0), K(-l - 1), 0);
                COND(E(IR_ICMP, 64, d, K(u - l - 1), IRC_UGE));
                continue;
            }
            for (j = 0; j < 2; j++) {
                /* the bytes of all rounds: [lo, hi) */
                int64_t cf = x[j]->a.coef, s = down ? -cf : cf;
                int a = E(IR_ADD, 64, E(IR_ADD, 64, v[j], E(IR_MUL, 64, X, K(cf), 0), 0), K(rem[j]), 0);
                int far = E(IR_ADD, 64, a, E(IR_MUL, 64, E(IR_SUB, 64, R, K(1), 0), K(s), 0), 0);
                lo[j] = s > 0 ? a : far;
                hi[j] = E(IR_ADD, 64, s > 0 ? far : a, K(x[j]->in->w / 8), 0);
            }
            COND(E(IR_OR, 64, E(IR_ICMP, 64, hi[0], lo[1], IRC_ULE), E(IR_ICMP, 64, hi[1], lo[0], IRC_ULE), 0));
        }
        for (k = 0; k < ncs; k++) {
            /* a store of some lanes side by side, from its first address on
               at most R elements, and another access */
            XWAcc *x[2] = { &A.acc[cs[k].i], &A.acc[cs[k].j] };
            int lo[2], hi[2], up = 0;
            for (j = 0; j < 2; j++) {
                XWAddr *a = &x[j]->a;
                int64_t rem, cf = a->coef, s = down ? -cf : cf;
                int t, sz = x[j]->in->w / 8;
                if (A.base[x[j]->base].n)
                    t = xw_eacc(&A, vb, x[j], X, &rem, orig);
                else
                    t = 0, rem = a->disp;
                if (a->cp) {
                    for (q = 0; H->param[q] != a->cp; q++)
                        ;
                    q = ir_res(f, pe->args[q]);
                    if (a->csx)
                        q = E(IR_SEXT, 32, q, 0, 0);
                    q = E(IR_MUL, 64, q, K(a->ccf), 0);
                    t = t ? E(IR_ADD, 64, t, q, 0) : q;
                    lo[j] = E(IR_ADD, 64, t, K(rem), 0);
                    hi[j] = E(IR_ADD, 64, lo[j], E(IR_MUL, 64, R, K(sz), 0), 0);
                } else {
                    int far;
                    t = E(IR_ADD, 64, E(IR_ADD, 64, t, E(IR_MUL, 64, X, K(cf), 0), 0), K(rem), 0);
                    far = E(IR_ADD, 64, t, E(IR_MUL, 64, E(IR_SUB, 64, R, K(1), 0), K(s), 0), 0);
                    lo[j] = s > 0 ? t : far;
                    hi[j] = E(IR_ADD, 64, s > 0 ? far : t, K(sz), 0);
                    up |= !j && s == sz && !x[0]->st && x[1]->in->w == x[0]->in->w;
                }
            }
            inpl |= up && x[0]->base == x[1]->base;
            if (up)     /* (what is loaded, moved down: never past the rounds' loads) */
                COND(E(IR_ICMP, 64, E(IR_ADD, 64, E(IR_SUB, 64, lo[1], lo[0], 0), K(-1), 0),
                       E(IR_ADD, 64, E(IR_MUL, 64, R, K(x[0]->in->w / 8), 0), K(-1), 0), IRC_UGE));
            else
                COND(E(IR_OR, 64, E(IR_ICMP, 64, hi[0], lo[1], IRC_ULE), E(IR_ICMP, 64, hi[1], lo[0], IRC_ULE), 0));
        }
        /* (a floating sum in the source's order of what the loop loads:
           its last rounds as they were, a lane after the other is no
           faster) */
        for (k = 0; k < p->nred; k++)
            few |= p->red[k].kind == XR_ORD && p->red[k].t[0].m < 0;
        p->notail = few;
        if (few)
            R = E(IR_AND, 64, R, K(-(int64_t)(p->U * p->L1)), 0);
        if (cond && !nchk && !fmm && !few && !ir_constv(f, cond, &kr)) {
            /* the loop as it was where the condition does not hold, else
               the vector loop alone, which does every round: a branch,
               nothing of the one kept over the other */
            cst = pecc_mallocz(f->nvals);
            split = !xw_outreads(&A, onb, NULL, cst);
        }
        if (split) {
            b0 = vb;
            if (!ir_constv(f, R, &kr)) {
                /* few rounds: the loop as it was, before anything of the
                   arrays is computed; more where it stores what it loads,
                   whose masked store the next run's load would wait for */
                IRBlock *Y;
                int t = E(IR_ICMP, 64, R, K(inpl ? p->L1 : 4), IRC_UGE), n = f->b[b0].nins;
                b1 = ir_block(f, f->b[h].start);
                Y = &f->b[b0];
                for (j = cut; j < n - 1; j++) {
                    /* (the test itself and the constant it may have made stay) */
                    IRIns *in = &Y->ins[j];
                    if (in->dst == ir_res(f, f->b[b0].ins[n - 1].b))
                        continue;
                    xw_moveins(f, in, b1);
                }
                few0 = t;
            }
            vb = ir_block(f, f->b[h].start);
        } else if (cond)
            R = xw_esel(f, vb, cond, R, K(0), orig);
        full = !cond && !nchk && !fmm && !few;
        /* few rounds: straight to the loop as it was, which a floating sum
           or maximum keeps anyway; the least of bytes or words takes long
           to find among the lanes, it keeps the loop for this */
        if (!split && !nchk && !p->rev && !ir_constv(f, R, &kr)) {
            int t = few ? p->U * p->L1 : fmm ? 8 : 0;
            for (k = 0; k < p->nred && full; k++)
                if (p->red[k].kind == XR_MM && p->red[k].ew < 32)
                    t = 16;
            if (t) {
                few0 = E(IR_ICMP, 64, R, K(t), IRC_UGE);
                b0 = vb, full = 0;
                vb = ir_block(f, f->b[h].start);
            }
        }
        p->crounds = ir_constv(f, R, &kr) && full && kr >= 0 && kr < 1 << 30 ? kr : -1;
        aux = pecc_malloc(p->naux * sizeof *aux);
        aux[0] = X, aux[1] = R;
        for (k = 2; k < p->naux; k++) {
            if (!A.auxb[k]) {
                aux[k] = A.aux[k];
                if (ir_constv(f, aux[k], &kr) && !xw_outside(&A, aux[k]))
                    aux[k] = K(kr);
                continue;
            }
            j = A.auxb[k] - 1;
            if (j == 999)
                aux[k] = E(IR_SEXT, 32, A.aux[k], 0, 0);    /* (a count that is an index) */
            else if (j >= 100) {
                /* (an array of the frame with an index from outside) */
                XWAcc *x = &A.acc[j - 100];
                XWAddr *b = &A.base[x->base];
                int t = b->t[0].v;
                if (b->t[0].ext)
                    t = E(IR_SEXT, 32, t, 0, 0);
                aux[k] = xw_efp(f, vb, x->a.disp, t, b->t[0].mult, orig);
            } else {
                if (!A.baseval[j])
                    A.baseval[j] = xw_ebase(f, vb, &A.base[j], orig);
                aux[k] = A.baseval[j];
            }
        }
        vl.op = IR_VLOOP, vl.t = IRT_I64, vl.orig = orig;
        vl.naux = p->naux, vl.aux = aux;
        f->vprog = pecc_realloc(f->vprog, (f->nvprog + 1) * sizeof *f->vprog);
        f->vprog[f->nvprog] = p;
        vl.imm = f->nvprog++;
        call = ir_emit(f, vb, &vl);
        for (k = 0; k < p->nred; k++) {
            IRIns cr = { 0 };
            cr.op = IR_CALLRES, cr.t = p->red[k].fl ? IRT_F64 : IRT_I64, cr.a = call, cr.imm = k + 1, cr.orig = orig;
            res[k] = ir_emit(f, vb, &cr);
        }
        for (r = 0; r < p->nred; r++) {
            int start = ir_res(f, f->b[pre].succ[pei].args[redprm[r]]);
            if (p->red[r].kind != XR_MM)
                continue;
            if (p->red[r].rmm >= 2) {
                if (!bad)
                    bad = E(IR_ICMP, 64, R, K(0), IRC_EQ);
                res[r] = xv_fmm_ir(f, vb, &mm[r], p->red[r].rmm, p->red[r].op == XB_MAXS, res[r], start, &bad, orig);
            } else
                res[r] = xv_mm_ir(f, vb, &mm[r], res[r], start, R, K(0), 64, orig);
        }
        H = &f->b[h];
        args = pecc_malloc((H->nparam + 1) * sizeof *args);
        for (k = 0, r = 0; k < H->nparam; k++) {
            int start = ir_res(f, f->b[pre].succ[pei].args[k]);
            if (mrg >> k & 1) {
                args[k] = start;
                continue;
            }
            args[k] = H->param[k] == A.i ? E(down ? IR_SUB : IR_ADD, A.iw, start, R, 0) : res[r++];
            if (bad) {
                IRIns in = { 0 };
                in.op = IR_SELECT, in.t = f->v[H->param[k]].t, in.w = 64, in.a = bad;
                in.b = start, in.c = args[k], in.orig = orig;
                args[k] = ir_emit(f, vb, &in);
            }
        }
#undef E
#undef K
#undef COND
        if (split) {
            int jb = ir_block(f, f->b[h].start), nv0 = f->nvals, *map = pecc_mallocz(nv0 * sizeof *map), nx;
            IRBlock *J, *B0;
            /* constants the header made: made before both */
            for (k = 1; k < nv0 && k < A.nv0; k++)
                if (cst[k] && ir_constv(f, k, &kr))
                    map[k] = xw_ek(f, b0, kr, orig);
            H = &f->b[h], J = &f->b[jb];
            J->nparam = J->aparam = H->nparam;
            J->param = pecc_malloc((H->nparam + 1) * sizeof *J->param);
            J->param_var = pecc_malloc((H->nparam + 1) * sizeof *J->param_var);
            for (k = 0; k < H->nparam; k++) {
                J->param[k] = map[H->param[k]] = ir_value(f, f->v[H->param[k]].t, 1, jb, k);
                J->param_var[k] = H->param_var[k];
            }
            xw_outreads(&A, onb, map, NULL);
            /* H's way out through J */
            J->term = IRT_BR, J->term_orig = orig;
            J->succ[0] = H->succ[ex];
            for (k = 0; k < J->succ[0].nargs; k++)
                if (map[nx = ir_res(f, J->succ[0].args[k])])
                    J->succ[0].args[k] = map[nx];
            for (k = 0; k < f->b[J->succ[0].to].npred; k++)
                if (f->b[J->succ[0].to].pred[k] == h)
                    f->b[J->succ[0].to].pred[k] = jb;
            H->succ[ex].to = jb, H->succ[ex].nargs = H->nparam;
            H->succ[ex].args = pecc_malloc((H->nparam + 1) * sizeof(int));
            for (k = 0; k < H->nparam; k++)
                H->succ[ex].args[k] = H->param[k];
            ir_add_pred(f, jb, h), ir_add_pred(f, jb, vb);
            V = &f->b[vb], B0 = &f->b[b0], pe = &f->b[pre].succ[pei];
            V->term = IRT_BR, V->term_orig = orig;
            V->succ[0].to = jb, V->succ[0].args = args, V->succ[0].nargs = H->nparam;
            if (b1 >= 0) {
                /* b0: enough rounds; b1: the condition */
                IRBlock *B1 = &f->b[b1];
                B0->term = IRT_CBR, B0->cond = few0, B0->term_orig = orig, B0->hint = b1 + 1;
                B0->succ[0].to = b1;
                B0->succ[1] = *pe, B0->succ[1].to = h;
                B0->succ[1].args = pecc_malloc((pe->nargs + 1) * sizeof(int));
                memcpy(B0->succ[1].args, pe->args, pe->nargs * sizeof(int));
                ir_add_pred(f, b1, b0);
                ir_add_pred(f, h, b1);
                H = &f->b[h], V = &f->b[vb], B0 = B1, pe = &f->b[pre].succ[pei];
            }
            B0->term = IRT_CBR, B0->cond = cond, B0->term_orig = orig, B0->hint = vb + 1;
            B0->succ[0].to = vb;
            B0->succ[1] = *pe, B0->succ[1].to = h;
            ir_add_pred(f, vb, b1 >= 0 ? b1 : b0);
            pe->args = NULL, pe->nargs = 0, pe->to = b0;
            ir_add_pred(f, b0, pre);
            H = &f->b[h];
            for (k = 0; k < H->npred; k++)
                if (H->pred[k] == pre)
                    H->pred[k] = b0;
            pecc_free(map);
            goto done;
        }
        V = &f->b[vb], H = &f->b[h], pe = &f->b[pre].succ[pei];
        V->term = IRT_BR, V->term_orig = orig;
        V->succ[0].to = h, V->succ[0].args = args, V->succ[0].nargs = H->nparam;
        if (few0) {
            IRBlock *B0 = &f->b[b0];
            B0->term = IRT_CBR, B0->cond = few0, B0->term_orig = orig, B0->hint = vb + 1;
            B0->succ[0].to = vb;
            B0->succ[1] = *pe, B0->succ[1].to = h;      /* (its arguments with it) */
            pe->args = NULL, pe->nargs = 0, pe->to = b0;
            ir_add_pred(f, h, b0);
            ir_add_pred(f, vb, b0);
            ir_add_pred(f, b0, pre);
            H = &f->b[h];
        } else {
            pecc_free(pe->args);
            pe->args = NULL, pe->nargs = 0, pe->to = vb;
            ir_add_pred(f, vb, pre);
        }
        for (k = 0; k < H->npred; k++)
            if (H->pred[k] == pre)
                H->pred[k] = vb;
        if (full) {
            /* every round is done: the loop goes */
            for (q = 0; q < A.nb; q++) {
                IRBlock *X2 = &f->b[order[q]];
                for (e = 0; e < (X2->term == IRT_CBR ? 2 : 1); e++) {
                    if (f->b[X2->succ[e].to].term == IRT_STOP || X2->succ[e].to == h)
                        ir_pred_drop(f, X2->succ[e].to, order[q]);
                    pecc_free(X2->succ[e].args);
                }
                memset(X2->succ, 0, sizeof X2->succ);
                for (j = 0; j < X2->nins; j++)
                    X2->ins[j].op = IR_NOP, X2->ins[j].dst = X2->ins[j].a = X2->ins[j].b = X2->ins[j].c = 0;
                X2->term = IRT_STOP, X2->cond = 0, X2->npred = 0, X2->nparam = 0;
            }
            if (ex) {
                IREdge t = H->succ[0];
                H->succ[0] = H->succ[1], H->succ[1] = t;
            }
            pecc_free(H->succ[1].args);
            memset(&H->succ[1], 0, sizeof H->succ[1]);
            H->term = IRT_BR, H->cond = 0;
        }
    done:
        pecc_free(cst);
    }
    p = NULL;
    ok = 1;
out:
    pecc_free(p), pecc_free(vp), pecc_free(uses);
    pecc_free(A.in), pecc_free(A.node), pecc_free(A.nd), pecc_free(A.zb), pecc_free(A.zb1);
    for (k = 0; k < 4; k++)
        pecc_free(A.map[k]);
    pecc_free(A.mm[0]), pecc_free(A.mm[1]);
    pecc_free(A.u), pecc_free(A.s), pecc_free(A.s6);
    return ok;
#undef XW_NO
#undef XW_NOV
#undef XW_CK
}
