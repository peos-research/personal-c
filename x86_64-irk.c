/* AVX-512's instructions made simpler in the IR (PECC-IR.md 7),
   part of x86_64-ir.c. xk_fold, one of the passes, where values may live
   in xmm16-31 (xa_x32: AVX512F and VL):

   * masks. C has them as integers, so the code generator moves each to a
     general register and back (kmov). A mask register made from an integer
     that &, |, ^ and ~ make of other masks is made of those by kand, kor
     ... (xk_tree); a vector tested, made of a mask, or masked by one, by
     the mask itself;
   * bitwise operations of up to three operands are one vpternlog, an and
     with a comparison's result a zero-masked move, a choice by one a
     vpblendm, or the minimum or maximum it is (xk_logic, xk_blend);
   * a masked move of an operation read there alone is the operation
     masked; merging into zeros is {z}; a comparison with zero is vptestm.

   xk_late, after every pass: a mask's test for a branch as kortest or
   ktest, a broadcast from memory an operand {1toN}, each load right
   before the instruction that can have it as its memory operand. */

#define XK_OPC(e) ((int)((e) & 255))
#define XK_MAP(e) ((int)((e) >> 8 & 3))
#define XK_PP(e) ((int)((e) >> 10 & 3))
#define XK_W(e) ((int)((e) >> 13 & 1))
#define XK_IMM(e) ((int)((e) >> 24 & 255))
#define XK_KEY(e) ((int)((e) & 0xfff))      /* opcode, map and pp */
#define XK_K(map, pp, opc) ((opc) | (map) << 8 | (pp) << 10)

/* the imm of instruction key with W of w bits (0: of mask registers), an
   immediate i (-1 none); 0: there is none */
static int64_t xk_enc(int key, int W, int w, int i)
{
    int row = vec_form_find(w != 0, key >> 8 & 3, key >> 10, W, key & 255, 0, 0);
    if (row < 0)
        return 0;
    return key | (int64_t)(w == 256) << 12 | (int64_t)W << 13 | (int64_t)XW_E << 14 | (w == 512 ? XE_L2 : 0)
        | (i >= 0 ? (int64_t)1 << 22 | (int64_t)(i & 255) << 24 : 0) | (int64_t)row << 40;
}

/* an XW_E instruction put before index *at of block bi, *at moved past it */
static int xk_put(IRFunc *f, int bi, int *at, int64_t imm, int t, int w, int a, int b, int orig)
{
    IRIns x = { 0 };
    if (!imm) {
        ir_fail(f, "an AVX-512 instruction not in the table");
        return 0;
    }
    x.op = IR_VOP, x.t = t, x.w = w, x.a = a, x.b = b, x.imm = imm, x.orig = orig;
    return ir_insert(f, bi, (*at)++, &x);
}

static IRIns *xk_vop(IRFunc *f, int v)
{
    IRIns *d = v ? ir_def(f, ir_res(f, v)) : NULL;
    return d && d->op == IR_VOP ? d : NULL;
}

/* v's definition when it is an XW_E instruction with this key (and no
   rounding), else NULL */
static IRIns *xk_is(IRFunc *f, int v, int key)
{
    IRIns *d = xk_vop(f, v);
    return d && XE_CLS(d->imm) == XW_E && XK_KEY(d->imm) == key && !(d->imm & XE_B) ? d : NULL;
}

static int xk_zero(IRFunc *f, int v)
{
    IRIns *d = xk_vop(f, v);
    return d && XE_CLS(d->imm) == XW_ZERO;
}

/* instructions of mask registers: pp and W by the bits */
static int64_t xk_kenc(int opc, int w)
{
    static const unsigned char p[4][2] = { { 1, 0 }, { 0, 0 }, { 1, 1 }, { 0, 1 } };
    int s = w <= 8 && (vec_isa & ISA_AVX512DQ) ? 0 : w <= 16 ? 1 : w <= 32 ? 2 : 3;
    return xk_enc(XK_K(1, p[s][0], opc), p[s][1], 0, -1);
}

/* the bits a mask instruction of w bits computes */
static int xk_kbits(int w)
{
    return w <= 8 && (vec_isa & ISA_AVX512DQ) ? 8 : w <= 16 ? 16 : w <= 32 ? 32 : 64;
}

/* the mask integer v holds (kmov from a mask register), or 0 */
static int xk_from(IRFunc *f, int v)
{
    IRIns *d = xk_vop(f, v);
    if (!d || XE_CLS(d->imm) != XW_E || d->t != IRT_I64 || XK_MAP(d->imm) != 1 || XK_OPC(d->imm) != 0x93)
        return 0;
    v = ir_res(f, d->b);
    return f->v[v].t == IRT_K && ir_def(f, v) ? v : 0;
}

/* whether instruction d is a kmov from a general register */
static int xk_isto(IRIns *d)
{
    return d->op == IR_VOP && d->t == IRT_K && XE_CLS(d->imm) == XW_E && XK_MAP(d->imm) == 1 && XK_OPC(d->imm) == 0x92;
}

/* The low w bits of integer v as masks: what a tree of &, |, ^, ~ over
   kmovs from mask registers costs in instructions of mask registers (gen:
   leaves that stay integers, a kmov each; dup: operations read elsewhere
   too, made twice; k: masks), then (at not NULL) made before *at */
typedef struct XKCost { int gen, dup, k, konly, ops; } XKCost;

static int xk_leafbits(IRFunc *f, int v)
{
    return ir_def(f, v)->w;
}

static int xk_tree(IRFunc *f, int v, int w, const int *uses, XKCost *c, int bi, int *at, int orig, int depth)
{
    IRIns *d;
    int k, x, y, op, i;
    int64_t m = 0, all = w >= 64 ? -1 : ((int64_t)1 << w) - 1;
    v = ir_res(f, v);
    d = ir_def(f, v);
    if ((k = xk_from(f, v))) {
        if (!at) {
            c->k++, c->konly += uses[v] == 1;
            return 1;
        }
        if (xk_leafbits(f, k) <= w)
            return k;
        return depth ? k : xk_put(f, bi, at, xk_kenc(0x90, w), IRT_K, w, 0, k, orig);
    }
    if (d && d->t == IRT_I64 && depth < 8) {
        switch (d->op) {
        case IR_ZEXT: case IR_SEXT:
            if (d->w >= w)
                return xk_tree(f, d->a, w, uses, c, bi, at, orig, depth);
            if (d->op == IR_ZEXT && (d->w == 8 || d->w == 16 || d->w == 32) && xk_kbits(d->w) == d->w)
                return xk_tree(f, d->a, d->w, uses, c, bi, at, orig, 0);
            break;
        case IR_AND: case IR_OR: case IR_XOR: case IR_NOT:
            if (d->w < w)
                break;
            x = ir_res(f, d->a), y = ir_res(f, d->b), op = d->op;
            for (i = 0; i < 2 && op != IR_NOT; i++) {
                if (ir_constv(f, i ? x : y, &m) && ((m & all) == all || (m & all) == 0)) {
                    if (i)
                        x = y;
                    if ((op == IR_AND) == ((m & all) == all) && op != IR_XOR)
                        return op == IR_AND || (m & all) == 0 ? xk_tree(f, x, w, uses, c, bi, at, orig, depth) : 0;
                    if (op == IR_XOR)
                        op = (m & all) ? IR_NOT : IR_ZEXT;
                    else
                        return 0;   /* (all ones or zeros: left to the constants' folding) */
                    break;
                }
            }
            if (op == IR_ZEXT)
                return xk_tree(f, x, w, uses, c, bi, at, orig, depth);
            if (!at) {
                c->ops++, c->dup += depth && uses[v] > 1;
                return xk_tree(f, x, w, uses, c, bi, at, orig, depth + 1)
                    && (op == IR_NOT || xk_tree(f, y, w, uses, c, bi, at, orig, depth + 1));
            }
            x = xk_tree(f, x, w, uses, c, bi, at, orig, depth + 1);
            if (op == IR_NOT)
                return xk_put(f, bi, at, xk_kenc(0x44, w), IRT_K, xk_kbits(w), 0, x, orig);
            y = xk_tree(f, y, w, uses, c, bi, at, orig, depth + 1);
            {
                /* (with one operand's complement: kandn, kxnor) */
                IRIns *dx = xk_vop(f, x), *dy = xk_vop(f, y);
                int nx = dx && dx->t == IRT_K && XE_CLS(dx->imm) == XW_E && dx->imm == xk_kenc(0x44, w);
                int ny = dy && dy->t == IRT_K && XE_CLS(dy->imm) == XW_E && dy->imm == xk_kenc(0x44, w);
                if (op == IR_AND && !nx && ny)
                    i = x, x = y, y = i, nx = 1;
                if (op == IR_AND && nx)
                    return xk_put(f, bi, at, xk_kenc(0x42, w), IRT_K, xk_kbits(w), ir_res(f, xk_vop(f, x)->b), y, orig);
            }
            return xk_put(f, bi, at, xk_kenc(op == IR_AND ? 0x41 : op == IR_OR ? 0x45 : 0x47, w), IRT_K, xk_kbits(w), x, y,
                          orig);
        }
    }
    if (!at) {
        c->gen++;
        return 1;
    }
    /* an integer: a kmov (of 8 bits: more bits come along, a mask that is
       depth 0 has them cleared by the caller's form) */
    {
        static const unsigned char pp[4] = { 1, 0, 3, 3 };
        int s = xk_kbits(w), q = s == 8 ? 0 : s == 16 ? 1 : s == 32 ? 2 : 3;
        return xk_put(f, bi, at, xk_enc(XK_K(1, pp[q], 0x92), q == 3, 0, -1), IRT_K, s, 0, v, orig);
    }
}

/* the bytes of the elements a mask of instruction d selects; 0 not known */
static int xk_esz(IRIns *d)
{
    int e = XK_KEY(d->imm), W = XK_W(d->imm), map = XK_MAP(d->imm), opc = XK_OPC(d->imm);
    XForm o;
    if (XE_CLS(d->imm) != XW_E || !xf_get(&o, XE_ROW(d->imm)))
        return 0;
    if (map == 1 && (opc == 0x6f || opc == 0x7f))
        return e >> 10 == 3 ? 1 + W : 4 + 4 * W;
    if (map == 1 && (opc == 0x10 || opc == 0x11 || opc == 0x28 || opc == 0x29) && e >> 10 < 2)
        return 4 + 4 * W;
    if (e == XK_K(2, 1, 0x66))
        return 1 + W;
    return o.v.tup == T_FV && (o.v.flags & VF_LMASK) ? o.v.esz : 0;
}

/* the mask a vector of all-ones and zero elements was made of (vpmovm2d
   ...), its elements' bytes in *es; or 0 */
static int xk_movm(IRFunc *f, int v, int *es)
{
    IRIns *d;
    if ((d = xk_is(f, v, XK_K(2, 2, 0x28))))
        *es = 1 + XK_W(d->imm);
    else if ((d = xk_is(f, v, XK_K(2, 2, 0x38))))
        *es = 4 + 4 * XK_W(d->imm);
    else
        return 0;
    return ir_res(f, d->b);
}

/* a bitwise operation's table: bit i of the result where the operands'
   bits are i's (a bit 2, b bit 1, c bit 0 in vpternlog's order: the
   destination, vvvv, rm); v's definition when it is one without a mask,
   its operands in o[3] (0 not read). A masked move is one too, of its
   mask, -k, as a vector of ones and zeros in elements of *es bytes */
static IRIns *xk_bitop(IRFunc *f, int v, int *o, int *tab, int *es)
{
    IRIns *d = v > 0 ? xk_vop(f, v) : NULL;
    int cls, opc, pp;
    *es = 0;
    if (!d || d->t != IRT_V)
        return NULL;
    if (d->k) {
        int key = XK_KEY(d->imm);
        if (XE_CLS(d->imm) != XW_E || (d->imm & XE_B) || !(*es = xk_esz(d)))
            return NULL;
        o[0] = -ir_res(f, d->k), o[1] = ir_res(f, d->a), o[2] = ir_res(f, d->b);
        if (key == XK_K(2, 1, 0x64) || key == XK_K(2, 1, 0x65) || key == XK_K(2, 1, 0x66))
            *tab = d->imm & XE_Z ? 0xa0 : 0xac;
        else if (XK_MAP(d->imm) == 1 && XK_OPC(d->imm) == 0x6f && XK_PP(d->imm))
            o[1] = ir_res(f, d->c), *tab = d->imm & XE_Z ? 0xa0 : 0xac;
        else
            return NULL;
        if (d->imm & XE_Z)
            o[1] = 0;
        return d;
    }
    cls = XE_CLS(d->imm), opc = XK_OPC(d->imm), pp = XK_PP(d->imm);
    o[0] = 0, o[1] = ir_res(f, d->a), o[2] = ir_res(f, d->b);
    if (cls == XW_ZERO || cls == XW_ONES) {
        o[1] = o[2] = 0, *tab = cls == XW_ONES ? 255 : 0;
        return d;
    }
    if (cls == XW_E && XK_KEY(d->imm) == XK_K(3, 1, 0x25) && !(d->imm & XE_B)) {
        o[0] = ir_res(f, d->c), *tab = XK_IMM(d->imm);
        return d;
    }
    if ((cls != XW_E && cls != XW_BIN) || XK_MAP(d->imm) != 1 || (d->imm & XE_B))
        return NULL;
    if (pp <= 1 && opc >= 0x54 && opc <= 0x57)
        *tab = opc == 0x54 ? 0x88 : opc == 0x55 ? 0x22 : opc == 0x56 ? 0xee : 0x66;
    else if (pp == 1 && (opc == 0xdb || opc == 0xdf || opc == 0xeb || opc == 0xef))
        *tab = opc == 0xdb ? 0x88 : opc == 0xdf ? 0x22 : opc == 0xeb ? 0xee : 0x66;
    else
        return NULL;
    return d;
}

typedef struct XKTree {
    int leaf[3], n;     /* values; a mask's -k */
    int es, mv;         /* its elements' bytes, a vector it was made to (vpmovm2d), or 0 */
} XKTree;

/* leaf v of t: -k when it is a mask's vector */
static int xk_leaf(IRFunc *f, const XKTree *t, int v)
{
    int es, k = v > 0 ? xk_movm(f, v, &es) : 0;
    return k && (!t->es || t->es == es) ? -k : v;
}

/* v's table over the leaves' (0xf0, 0xcc, 0xaa) */
static int xk_table(IRFunc *f, const XKTree *t, int v)
{
    static const unsigned char base[3] = { 0xf0, 0xcc, 0xaa };
    int i, o[3], tab, es, in[3] = { 0, 0, 0 }, r = 0;
    v = v > 0 ? ir_res(f, v) : v, es = xk_leaf(f, t, v);
    for (i = 0; i < t->n; i++)
        if (t->leaf[i] == v || t->leaf[i] == es)
            return base[i];
    if (!v || !xk_bitop(f, v, o, &tab, &es))
        return 0;
    for (i = 0; i < 3; i++)
        if (o[i])
            in[i] = xk_table(f, t, o[i]);
    for (i = 0; i < 8; i++)
        if (tab >> ((in[0] >> i & 1) << 2 | (in[1] >> i & 1) << 1 | (in[2] >> i & 1)) & 1)
            r |= 1 << i;
    return r;
}

/* es: the elements of a v that is a mask */
static int xk_leaf_add(IRFunc *f, XKTree *t, int v, int es)
{
    int i, l = xk_leaf(f, t, v);
    if (l < 0) {
        if (v > 0)
            xk_movm(f, v, &es);
        for (i = 0; i < t->n; i++)
            if (t->leaf[i] < 0 && t->leaf[i] != l)
                break;
        if (i < t->n || (t->es && t->es != es)) {
            /* (a second mask: its vector as it is) */
            if (v < 0)
                return 0;
            l = v;
        } else {
            t->es = es;
            if (v > 0)
                t->mv = v;
        }
    }
    v = l;
    for (i = 0; i < t->n; i++)
        if (t->leaf[i] == v)
            return 1;
    if (t->n == 3)
        return 0;
    t->leaf[t->n++] = v;
    return 1;
}

/* whether value v (as a register) is zero above w bits */
static int xk_fits(IRFunc *f, int v, int w)
{
    IRIns *d = ir_def(f, ir_res(f, v));
    return d && d->t == IRT_V && (d->op == IR_VOP || d->op == IR_LOAD) && d->w <= w;
}

/* bits [i + n) of table t the same as [i]: does it depend on input q */
static int xk_dep(int t, int q)
{
    static const unsigned char m[3] = { 0x0f, 0x33, 0x55 };
    static const unsigned char s[3] = { 4, 2, 1 };
    return ((t >> s[q] ^ t) & m[q]) != 0;
}

/* comparison d (of masks: vpcmp, vcmpps ...) with its predicate the other
   way, when it has one and no mask of its own */
static int64_t xk_inv(IRIns *d)
{
    int k = XK_KEY(d->imm);
    if (XE_CLS(d->imm) != XW_E || d->t != IRT_K || d->k)
        return 0;
    if (k == XK_K(3, 1, 0x1e) || k == XK_K(3, 1, 0x1f) || k == XK_K(3, 1, 0x3e) || k == XK_K(3, 1, 0x3f)
        || k == XK_K(1, 0, 0xc2) || k == XK_K(1, 1, 0xc2))
        return d->imm ^ (int64_t)4 << 24;
    if (k == XK_K(2, 1, 0x27) || k == XK_K(2, 1, 0x26) || k == XK_K(2, 2, 0x27) || k == XK_K(2, 2, 0x26))
        /* vptestm, vptestnm */
        return (d->imm & ~((int64_t)3 << 10 | (int64_t)0xfff << 40))
            | (xk_enc(k ^ 3 << 10, XK_W(d->imm), d->imm & XE_L2 ? 512 : d->imm >> 12 & 1 ? 256 : 128, -1)
               & ((int64_t)3 << 10 | (int64_t)0xfff << 40));
    return 0;
}

/* a shift by a constant without a mask: its /digit (6 left, 2 right
   logical), the elements' bits in *w, the count in *c; else 0 */
static int xk_shift(IRIns *d, int *w, int *c)
{
    int opc, dig, cls = XE_CLS(d->imm);
    if (d->op != IR_VOP || (cls != XW_SHI && cls != XW_E) || d->k || XK_MAP(d->imm) != 1 || XK_PP(d->imm) != 1)
        return 0;
    opc = XK_OPC(d->imm), dig = (int)(d->imm >> 19 & 7);
    if ((opc != 0x72 && opc != 0x73) || (dig != 6 && dig != 2))
        return 0;
    *w = opc == 0x72 ? 32 : 64, *c = XK_IMM(d->imm);
    return dig;
}

/* x << c | x >> (32 or 64) - c (|, or ^: no bit is in both): vprold,
   vprolq */
static int xk_rotate(IRFunc *f, IRIns *in, const int *uses)
{
    int o[3], tab, es, wa, wb, ca, cb, da, db, row;
    IRIns *a, *b;
    if (!xk_bitop(f, in->dst, o, &tab, &es) || o[0] || !o[1] || !o[2] || (tab != 0xee && tab != 0x66))
        return 0;
    a = ir_def(f, o[1]), b = ir_def(f, o[2]);
    if (!a || !b || a == b || uses[o[1]] != 1 || uses[o[2]] != 1 || a->w != in->w || b->w != in->w
        || !(da = xk_shift(a, &wa, &ca)) || !(db = xk_shift(b, &wb, &cb)) || da == db || wa != wb
        || ca + cb != wa || !ca || !cb || ir_res(f, a->b) != ir_res(f, b->b))
        return 0;
    if ((row = vec_form_find(1, 1, 1, wa == 64, 0x72, 1, 0)) < 0)
        return 0;
    in->a = 0, in->b = ir_res(f, a->b), in->c = 0;
    in->imm = XK_K(1, 1, 0x72) | (int64_t)(in->w == 256) << 12 | (int64_t)(wa == 64) << 13 | (int64_t)XW_E << 14
        | (int64_t)1 << 19 | (int64_t)1 << 22 | (int64_t)(da == 6 ? ca : cb) << 24 | (in->w == 512 ? XE_L2 : 0)
        | (int64_t)row << 40;
    return 1;
}

/* instruction (bi, j), a bitwise operation: with those it reads that
   nothing else does, one of at most three operands. 1 when changed */
static int xk_logic(IRFunc *f, int bi, int j, int *uses)
{
    IRIns *in = &f->b[bi].ins[j], *d;
    XKTree t = { { 0 }, 0, 0, 0 };
    int o[3], tab, i, q, w = in->w, grown = 0, had = 0, es, k, m, L[3], kroot, n, orig = in->orig;
    if (in->dst && xk_rotate(f, in, uses))
        return 1;
    if (!in->dst || !xk_bitop(f, in->dst, o, &tab, &es) || XE_CLS(in->imm) == XW_ZERO || XE_CLS(in->imm) == XW_ONES)
        return 0;
    for (i = 0; i < 3; i++)
        if (o[i]) {
            had++;
            xk_leaf_add(f, &t, o[i], es);
        }
    kroot = in->k != 0;
    /* the operands' own operations */
    for (i = 0; i < t.n; i++) {
        XKTree n2 = { { 0 }, 0, 0, 0 };
        d = xk_bitop(f, t.leaf[i], o, &tab, &es);
        if (!d || t.leaf[i] == in->dst || (d->w != w && XE_CLS(d->imm) != XW_ZERO && !(tab == 255 && d->w > w))
            || (uses[t.leaf[i]] != 1 && XE_CLS(d->imm) != XW_ZERO && XE_CLS(d->imm) != XW_ONES))
            continue;
        for (q = 0; q < t.n; q++)
            if (q != i)
                xk_leaf_add(f, &n2, t.leaf[q] < 0 && t.mv ? t.mv : t.leaf[q], t.es);
        for (q = 0; q < 3; q++)
            if (o[q] && !xk_leaf_add(f, &n2, o[q], es))
                break;
        if (q < 3)
            continue;
        t = n2;
        grown++, i = -1;
    }
    /* (each operation in it once: the table by the instructions) */
    {
        XKTree top = t;
        int in0[3], r = 0, t0, e0;
        xk_bitop(f, in->dst, o, &t0, &e0);
        for (i = 0; i < 3; i++)
            in0[i] = o[i] ? xk_table(f, &top, o[i]) : 0;
        for (i = 0; i < 8; i++)
            if (t0 >> ((in0[0] >> i & 1) << 2 | (in0[1] >> i & 1) << 1 | (in0[2] >> i & 1)) & 1)
                r |= 1 << i;
        tab = r;
    }
    for (i = n = 0; i < t.n; i++)
        if (xk_dep(tab, i))
            L[n++] = i;
    if (!n) {
        /* no operand matters */
        in->a = in->b = in->c = in->k = 0;
        if (!tab) {
            in->imm = 0xef | 1 << 8 | 1 << 10 | (int64_t)XW_ZERO << 14;
            return 1;
        }
        if (XE_CLS(in->imm) == XW_E && XK_KEY(in->imm) == XK_K(3, 1, 0x25) && XK_IMM(in->imm) == 255 && !had)
            return 0;
        if (w == 512)
            in->imm = xk_enc(XK_K(3, 1, 0x25), 0, 512, 255);
        else
            in->imm = 0x76 | 1 << 8 | 1 << 10 | (int64_t)(w == 256) << 12 | (int64_t)XW_ONES << 14;
        return 1;
    }
    if (n == 1 && t.leaf[L[0]] > 0 && tab == (L[0] == 0 ? 0xf0 : L[0] == 1 ? 0xcc : 0xaa) && xk_fits(f, t.leaf[L[0]], w)) {
        ir_alias(f, in, t.leaf[L[0]]);
        return 1;
    }
    /* a comparison's result among them: the others by its mask */
    for (q = 0; q < n && t.leaf[L[q]] > 0; q++)
        ;
    if (q < n) {
        static const unsigned char hi[3] = { 0xf0, 0xcc, 0xaa }, sh[3] = { 4, 2, 1 };
        int one, zer, p, f1 = -1, f0 = -1, lk = L[q];
        k = -t.leaf[lk], es = t.es;
        one = tab & hi[lk], one |= one >> sh[lk];
        zer = tab & (hi[lk] ^ 255), zer |= zer << sh[lk];
        for (p = 0; p < n; p++)
            if (p != q) {
                if (one == hi[L[p]])
                    f1 = t.leaf[L[p]];
                if (zer == hi[L[p]])
                    f0 = t.leaf[L[p]];
            }
        if (one == 0)
            f1 = 0;
        if (zer == 0)
            f0 = 0;
        if (f1 == 0 && f0 > 0) {
            /* (where the mask is clear) */
            IRIns *c = ir_def(f, k);
            int64_t ci = c && uses[k] == 1 && (!t.mv || uses[t.mv] == 1) ? xk_inv(c) : 0;
            if (ci)
                c->imm = ci, f1 = f0, f0 = 0;
            else
                f1 = -1;
        }
        if (f1 > 0 && f0 >= 0 && (!t.mv || ir_def(f, t.mv)->w >= w)) {
            int64_t e;
            if (f0)
                e = xk_enc(XK_K(2, 1, es < 4 ? 0x66 : 0x64), es == 2 || es == 8, w, -1);
            else
                e = xk_enc(XK_K(1, es < 4 ? 3 : 2, 0x6f), es == 2 || es == 8, w, -1) | XE_Z;
            if (kroot && !grown && ir_res(f, in->b) == f1 && (f0 ? ir_res(f, in->a) == f0 || ir_res(f, in->c) == f0 : 1))
                return 0;
            uses[k]++;
            in->a = f0, in->b = f1, in->c = 0, in->k = k, in->imm = e;
            return 1;
        }
        if (!t.mv || ir_def(f, t.mv)->w != w || kroot || !grown)
            return 0;
        t.leaf[lk] = t.mv;      /* (its vector an operand) */
    }
    if (kroot)
        return 0;
    if (!grown && n == had)
        return 0;
    if (n == 2) {
        /* and, or, xor, andn of the two (as vpandd ... of zmm registers) */
        int x = t.leaf[L[0]], y = t.leaf[L[1]], two = 0, opc = 0;
        static const unsigned char b3[3] = { 0xf0, 0xcc, 0xaa };
        int X = b3[L[0]], Y = b3[L[1]];
        if (tab == (X & Y))
            opc = 0xdb;
        else if (tab == (X | Y))
            opc = 0xeb;
        else if (tab == (X ^ Y))
            opc = 0xef;
        else if (tab == (~X & Y & 255))
            opc = 0xdf;
        else if (tab == (X & ~Y & 255))
            opc = 0xdf, two = x, x = y, y = two;
        if (opc) {
            in->a = x, in->b = y, in->c = 0;
            in->imm = w == 512 ? xk_enc(XK_K(1, 1, opc), 0, 512, -1)
                : (opc | 1 << 8 | 1 << 10 | (int64_t)(w == 256) << 12 | (int64_t)XW_BIN << 14);
            return 1;
        }
    }
    /* vpternlog: the destination's operand one read here alone, a load rm's */
    {
        int p[3] = { -1, -1, -1 }, imm = 0;     /* (which leaf the destination, vvvv, rm is) */
        for (i = 0; i < n && n == 3; i++)
            if (p[0] < 0 && uses[t.leaf[L[i]]] == 1 && !((d = ir_def(f, t.leaf[L[i]])) && d->op == IR_LOAD))
                p[0] = L[i];
        if (n == 3 && p[0] < 0)
            p[0] = L[0];
        for (i = 0; i < n; i++)
            if (L[i] != p[0] && p[2] < 0 && (d = ir_def(f, t.leaf[L[i]])) && d->op == IR_LOAD)
                p[2] = L[i];
        for (i = 0; i < n; i++)
            if (L[i] != p[0] && L[i] != p[2]) {
                if (p[2] < 0)
                    p[2] = L[i];
                else
                    p[1] = L[i];
            }
        for (i = 0; i < 8; i++) {
            int x = 0;      /* the leaves' index of vpternlog's i */
            for (q = 0; q < 3; q++)
                if (p[q] >= 0 && (i >> (2 - q) & 1))
                    x |= 4 >> p[q];
            if (tab >> x & 1)
                imm |= 1 << i;
        }
        in = &f->b[bi].ins[j];
        m = p[1] >= 0 ? t.leaf[p[1]] : t.leaf[p[2]];
        if (n == 1 && !grown && XK_KEY(in->imm) == XK_K(3, 1, 0x25) && XK_IMM(in->imm) == imm && ir_res(f, in->b) == t.leaf[p[2]]
            && ir_res(f, in->a) == m && !in->c)
            return 0;
        in->c = p[0] >= 0 ? t.leaf[p[0]] : 0, in->a = m, in->b = t.leaf[p[2]];
        in->imm = xk_enc(XK_K(3, 1, 0x25), 0, w, imm), in->orig = orig;
        return 1;
    }
}

/* operation v (read once) as its EVEX instruction of es-byte elements, to
   have a mask: its imm, or 0 */
static int64_t xk_maskable(IRFunc *f, int v, int w, int es, const int *uses)
{
    IRIns *d = xk_vop(f, v);
    const XEForm *e;
    XForm o;
    int64_t imm;
    int W, row, opc;
    if (!d || d->k || uses[ir_res(f, v)] != 1 || d->w != w || d->t != IRT_V)
        return 0;
    if (XE_CLS(d->imm) == XW_E) {
        if (!xf_get(&o, XE_ROW(d->imm)) || o.dst != 'R' || (o.v.flags & (VF_NK | VF_KREQ)))
            return 0;
        return xk_esz(d) == es ? d->imm : 0;
    }
    if (XE_CLS(d->imm) != XW_BIN && XE_CLS(d->imm) != XW_UN)
        return 0;
    opc = XK_OPC(d->imm);
    if (XK_MAP(d->imm) == 1 && XK_PP(d->imm) == 1 && (opc == 0xdb || opc == 0xdf || opc == 0xeb || opc == 0xef))
        W = es == 8;
    else {
        e = xe_find(XK_MAP(d->imm), opc, XK_PP(d->imm));
        if (!e || e->nopc)
            return 0;
        W = e->w == XEW_V ? (XK_PP(d->imm) & 1) : e->w == XEW_1;
        if (XK_MAP(d->imm) != 1 && e->w == XEW_V)
            return 0;
    }
    row = vec_form_find(1, XK_MAP(d->imm), XK_PP(d->imm), W, opc, 0, 0);
    if (row < 0 || !xf_get(&o, row) || o.dst != 'R' || o.v.tup != T_FV || o.v.esz != es || !xf_isv(o.R)
        || (o.v.flags & (VF_NK | VF_KREQ)) || !(o.v.flags & VF_LMASK))
        return 0;
    imm = d->imm & ~((int64_t)31 << 14 | (int64_t)1 << 13 | (int64_t)0xfff << 40);
    return imm | (int64_t)XW_E << 14 | (int64_t)W << 13 | (int64_t)row << 40;
}

static int xk_commut(int64_t e)
{
    switch (XK_KEY(e)) {
    case XK_K(1, 1, 0xfe): case XK_K(1, 1, 0xd4): case XK_K(1, 1, 0xfc): case XK_K(1, 1, 0xfd): case XK_K(1, 1, 0xdb):
    case XK_K(1, 1, 0xeb): case XK_K(1, 1, 0xef): case XK_K(1, 1, 0xf4): case XK_K(1, 1, 0xd5): case XK_K(2, 1, 0x40):
    case XK_K(2, 1, 0x28): case XK_K(2, 1, 0x39): case XK_K(2, 1, 0x3b): case XK_K(2, 1, 0x3d): case XK_K(2, 1, 0x3f):
    case XK_K(2, 1, 0x26): case XK_K(2, 1, 0x27): case XK_K(2, 2, 0x26): case XK_K(2, 2, 0x27):
        return 1;
    }
    return 0;
}

/* a masked move (vpblendm: a where the mask is clear, b where it is set;
   vmovdqa32 ... {z}, or merging into c): a minimum or maximum, or the
   operation that made b with the mask. 1 when changed */
static int xk_blend(IRFunc *f, IRIns *in, const int *uses)
{
    int key = XK_KEY(in->imm), blend = key == XK_K(2, 1, 0x64) || key == XK_K(2, 1, 0x65) || key == XK_K(2, 1, 0x66);
    int es, a, b, k, W = XK_W(in->imm);
    IRIns *c, *d;
    int64_t e;
    if (!in->k || (in->imm & XE_B))
        return 0;
    if (!blend && (XK_MAP(in->imm) != 1 || (XK_OPC(in->imm) != 0x6f && !((XK_OPC(in->imm) == 0x10 || XK_OPC(in->imm) == 0x28)
                                                                          && XK_PP(in->imm) < 2))))
        return 0;
    if (blend && (in->imm & XE_Z))
        return 0;
    k = ir_res(f, in->k), b = ir_res(f, in->b), a = blend ? ir_res(f, in->a) : ir_res(f, in->c);
    es = key == XK_K(2, 1, 0x65) ? 4 + 4 * W : xk_esz(in);
    if (!es)
        return 0;
    c = ir_def(f, k);
    if (blend && c && XE_CLS(c->imm) == XW_E && c->op == IR_VOP && !c->k && c->w >= 0 && !(c->imm & XE_B)
        && (int)(in->imm >> 12 & 1) == (int)(c->imm >> 12 & 1) && !((in->imm ^ c->imm) & XE_L2)) {
        int p = ir_res(f, c->a), q = ir_res(f, c->b), ck = XK_KEY(c->imm), i = XK_IMM(c->imm), sw = b == q && a == p;
        int uns = ck == XK_K(3, 1, 0x1e) || ck == XK_K(3, 1, 0x3e), ces, max;
        if ((sw || (b == p && a == q)) && (uns || ck == XK_K(3, 1, 0x1f) || ck == XK_K(3, 1, 0x3f)) && (i & 3) && (i & 3) != 3) {
            /* k ? p : q of p < q (1), p <= q (2), p >= q (5), p > q (6) */
            ces = ck == XK_K(3, 1, 0x1e) || ck == XK_K(3, 1, 0x1f) ? 4 + 4 * XK_W(c->imm) : 1 + XK_W(c->imm);
            max = (i > 4) != sw;
            if (ces == es) {
                static const short op[2][4] = {     /* signed, unsigned; min of 1, 2, 4 or 8 bytes */
                    { XK_K(2, 1, 0x38), XK_K(1, 1, 0xea), XK_K(2, 1, 0x39), XK_K(2, 1, 0x39) },
                    { XK_K(1, 1, 0xda), XK_K(2, 1, 0x3a), XK_K(2, 1, 0x3b), XK_K(2, 1, 0x3b) } };
                int o = op[uns][es == 1 ? 0 : es == 2 ? 1 : es == 4 ? 2 : 3];
                o += max ? 4 : 0;
                e = xk_enc(o, es == 8, in->w, -1);
                if (e) {
                    in->a = p, in->b = q, in->k = 0, in->imm = e;
                    return 1;
                }
            }
        }
        if ((ck == XK_K(1, 0, 0xc2) || ck == XK_K(1, 1, 0xc2)) && es == (ck == XK_K(1, 1, 0xc2) ? 8 : 4)
            && (sw || (b == p && a == q)) && (i == 1 || i == 0x11 || i == 0xe || i == 0x1e)) {
            /* p < q ? p : q as vminps has it (q where either is a NaN) */
            max = (i == 1 || i == 0x11) == sw;
            e = xk_enc(XK_K(1, XK_PP(c->imm), max ? 0x5f : 0x5d), es == 8, in->w, -1);
            if (e) {
                in->a = sw ? q : p, in->b = sw ? p : q, in->k = 0, in->imm = e;
                return 1;
            }
        }
    }
    if (blend && xk_zero(f, a)) {
        in->a = 0;
        in->imm = xk_enc(XK_K(1, es < 4 ? 3 : 2, 0x6f), es == 2 || es == 8, in->w, -1) | XE_Z;
        return 1;
    }
    /* the operation itself masked */
    if ((e = xk_maskable(f, b, in->w, es, uses))) {
        XForm o;
        d = ir_def(f, b);
        if (!xf_get(&o, XE_ROW(e)))
            return 0;
        if ((d->c && (in->imm & XE_Z)) || !d->c || ir_res(f, d->c) == a) {
            in->a = d->a, in->b = d->b, in->c = in->imm & XE_Z ? d->c : a, in->imm = e | (in->imm & XE_Z);
            return 1;
        }
    }
    return 0;
}

/* bits from which integer v, logic of masks' values, is zero */
static int xk_mbits(IRFunc *f, int v, int depth)
{
    IRIns *d = ir_def(f, ir_res(f, v));
    int x, y;
    if (d && d->t == IRT_I64 && depth < 6 && (d->op == IR_AND || d->op == IR_OR || d->op == IR_XOR)) {
        x = xk_mbits(f, d->a, depth + 1), y = xk_mbits(f, d->b, depth + 1);
        x = d->op == IR_AND ? (x < y ? x : y) : x > y ? x : y;
        return x < d->w ? x : d->w;
    }
    return ir_zbits(f, v);
}

/* the bits a kmov to a general register moves */
static int xk_movbits(IRIns *d)
{
    int pp = XK_PP(d->imm);
    return XK_W(d->imm) ? 64 : pp == 1 ? 8 : pp == 0 ? 16 : 32;
}

/* The or of masks a << n and b of n bits as one kunpck and a kmov, at
   (bi, *at); masks are read in the block that sets them */
static int xk_unpack(IRFunc *f, int bi, int *at, const int *uses)
{
    IRIns *in = &f->b[bi].ins[*at], *d, *h, *l;
    int i, x, y, k, n, v, orig = in->orig;
    int64_t c;
    if (in->op != IR_OR || in->t != IRT_I64 || in->w < 32)
        return 0;
    for (i = 0; i < 2; i++) {
        x = ir_res(f, i ? in->b : in->a), y = ir_res(f, i ? in->a : in->b);
        d = ir_def(f, x);
        if (!d || d->op != IR_SHL || uses[x] != 1 || uses[y] != 1 || !ir_constv(f, d->b, &c) || (c != 8 && c != 16 && c != 32)
            || d->w < 2 * c || in->w < 2 * c || uses[ir_res(f, d->a)] != 1 || !xk_from(f, d->a) || !xk_from(f, y))
            continue;
        h = ir_def(f, ir_res(f, d->a)), l = ir_def(f, y), n = (int)c;
        x = xk_from(f, d->a), k = xk_from(f, y);
        if (xk_movbits(h) != n || xk_movbits(l) != n || f->v[x].block != bi || f->v[k].block != bi)
            continue;
        v = xk_put(f, bi, at, xk_enc(XK_K(1, n == 8, 0x4b), n == 32, 0, -1), IRT_K, 2 * n, x, k, orig);
        if (f->fail)
            return 0;
        in = &f->b[bi].ins[*at];
        in->op = IR_VOP, in->a = 0, in->b = v, in->c = 0, in->w = 64;
        in->imm = xk_enc(XK_K(1, n == 8 ? 0 : 3, 0x93), n == 32, 0, -1);
        return 1;
    }
    return 0;
}

/* &, |, ^ of two masks moved to general registers for it alone: done in
   mask registers, and one kmov (after xk_test, which takes them as
   kortest's operands) */
static int xk_logick(IRFunc *f, int bi, int *at, const int *uses)
{
    IRIns *in = &f->b[bi].ins[*at], *x, *y;
    int a = ir_res(f, in->a), b = ir_res(f, in->b), ka, kb, v, n;
    int64_t e;
    if (in->t != IRT_I64 || (in->op != IR_AND && in->op != IR_OR && in->op != IR_XOR) || in->w < 32 || !(ka = xk_from(f, a))
        || !(kb = xk_from(f, b)) || a == b || uses[a] != 1 || uses[b] != 1 || f->v[ka].block != bi || f->v[kb].block != bi)
        return 0;
    x = ir_def(f, a), y = ir_def(f, b), e = x->imm, n = xk_movbits(x);
    if (e != y->imm || n > in->w)
        return 0;
    v = xk_put(f, bi, at, xk_kenc(in->op == IR_AND ? 0x41 : in->op == IR_OR ? 0x45 : 0x47, n), IRT_K, n, ka, kb, in->orig);
    if (f->fail)
        return 0;
    in = &f->b[bi].ins[*at];
    in->op = IR_VOP, in->a = 0, in->b = v, in->c = 0, in->w = 64, in->imm = e;
    return 1;
}

static int xk_fold(IRFunc *f)
{
    int i, j, n = 0, *uses;
    if (!f->vmode || !xa_x32)
        return 0;
    uses = pecc_malloc(f->nvals * sizeof *uses);
    ir_count_uses(f, uses);
    for (i = 0; i < f->nblocks && !f->fail; i++)
        for (j = 0; j < f->b[i].nins && !f->fail; j++) {
            IRIns *in = &f->b[i].ins[j], *d;
            int a, b, k, es, key, cls = XE_CLS(in->imm), did = 0;
            int64_t m, e;
            if (in->op == IR_LOAD && in->t == IRT_V && !in->vol && in->w >= 128) {
                /* zeros or ones in read-only data */
                const unsigned char *p;
                ir_rodata_anon = 1;
                p = ir_rodata_bytes(&in->m, 0, in->w / 8, NULL);
                ir_rodata_anon = 0;
                if (p && (*p == 0 || *p == 255) && !memcmp(p, p + 1, in->w / 8 - 1)) {
                    int ones = *p != 0;
                    in->op = IR_VOP, in->ro = 0;
                    memset(&in->m, 0, sizeof in->m);
                    in->imm = !ones ? 0xef | 1 << 8 | 1 << 10 | (int64_t)XW_ZERO << 14
                        : in->w == 512 ? xk_enc(XK_K(3, 1, 0x25), 0, 512, 255)
                        : 0x76 | 1 << 8 | 1 << 10 | (int64_t)(in->w == 256) << 12 | (int64_t)XW_ONES << 14;
                    n++;
                }
                continue;
            }
            if (in->op == IR_VMASK && cls == XW_E && in->b && in->dst && xk_zero(f, in->b)) {
                XForm o;
                if (xf_get(&o, XE_ROW(in->imm)) && !(o.v.flags & VF_KREQ)) {
                    in->b = 0, in->imm |= XE_Z;
                    n++;
                }
                continue;
            }
            if (in->op == IR_ZEXT && in->dst && in->t == IRT_I64 && xk_mbits(f, in->a, 0) <= in->w) {
                ir_alias(f, in, ir_res(f, in->a));
                n++;
                continue;
            }
            if (in->op == IR_OR && in->dst && xk_unpack(f, i, &j, uses)) {
                uses = pecc_realloc(uses, f->nvals * sizeof *uses);
                ir_count_uses(f, uses);
                n++;
                continue;
            }
            if (in->op != IR_VOP || !in->dst)
                continue;
            key = XK_KEY(in->imm);
            if (cls == XW_UN && key == XK_K(1, 1, 0x6f) && in->b && xk_fits(f, in->b, in->w)) {
                /* a move of a register already zero above */
                ir_alias(f, in, ir_res(f, in->b));
                n++;
                continue;
            }
            if (cls == XW_E && in->t == IRT_K) {
                if (xk_isto(in)) {
                    /* a mask from an integer */
                    XKCost c = { 0 };
                    IRIns *s;
                    b = ir_res(f, in->b);
                    s = ir_def(f, b);
                    if (s && s->t == IRT_I64 && (s->op == IR_ZEXT || s->op == IR_SEXT) && s->w >= in->w
                        && f->v[ir_res(f, s->a)].t == IRT_I64) {
                        in->b = ir_res(f, s->a);
                        n++, j--;
                        continue;
                    }
                    if (xk_tree(f, b, in->w, uses, &c, i, NULL, in->orig, 0) && c.k && c.gen + c.dup <= 1 + c.konly) {
                        int at = j, w = in->w, v;
                        v = xk_tree(f, b, w, uses, &c, i, &at, in->orig, 0);
                        if (f->fail)
                            break;
                        ir_alias(f, &f->b[i].ins[at], v);
                        j = at;
                        n++;
                        uses = pecc_realloc(uses, f->nvals * sizeof *uses);
                        ir_count_uses(f, uses);
                    }
                    continue;
                }
                /* a comparison with zero: vptestm, vptestnm (of the and it
                   is of); less than zero: vpmovd2m */
                a = ir_res(f, in->a), b = ir_res(f, in->b), es = 0;
                {
                    int p = -1, w = in->imm & XE_L2 ? 512 : in->imm >> 12 & 1 ? 256 : 128, W = XK_W(in->imm), x;
                    if (key == XK_K(3, 1, 0x1f) || key == XK_K(3, 1, 0x1e))
                        es = 4 + 4 * W, p = XK_IMM(in->imm) & 7;
                    else if (key == XK_K(3, 1, 0x3f) || key == XK_K(3, 1, 0x3e))
                        es = 1 + W, p = XK_IMM(in->imm) & 7;
                    else if (key == XK_K(1, 1, 0x76) || key == XK_K(2, 1, 0x29))
                        es = 4 + 4 * W, p = 0;
                    else if (key == XK_K(1, 1, 0x74) || key == XK_K(1, 1, 0x75))
                        es = 1 + (key & 1), p = 0;
                    x = p < 0 ? 0 : xk_zero(f, b) ? a : xk_zero(f, a) ? b : 0;
                    if (x && (p == 0 || p == 4)) {
                        e = xk_enc(XK_K(2, p ? 1 : 2, es < 4 ? 0x26 : 0x27), es == 2 || es == 8, w, -1);
                        in->a = in->b = x, in->imm = e;
                        did = 1;
                        key = XK_KEY(e);
                    } else if (x && x == a && !in->k && p == 1 && (key == XK_K(3, 1, 0x1f) || key == XK_K(3, 1, 0x3f))
                               && (es < 4 || (vec_isa & ISA_AVX512DQ))) {
                        in->a = 0, in->b = x;
                        in->imm = xk_enc(XK_K(2, 2, es < 4 ? 0x29 : 0x39), es == 2 || es == 8, w, -1);
                        n++;
                        continue;
                    }
                }
                a = ir_res(f, in->a), b = ir_res(f, in->b);
                if ((key == XK_K(2, 1, 0x26) || key == XK_K(2, 1, 0x27) || key == XK_K(2, 2, 0x26) || key == XK_K(2, 2, 0x27))
                    && a == b) {
                    int o[3], tab, wd = in->imm & XE_L2 ? 512 : in->imm >> 12 & 1 ? 256 : 128;
                    es = (key & 1 ? 4 : 1) << XK_W(in->imm);
                    d = xk_bitop(f, a, o, &tab, &es);
                    if (d && !d->k && tab == 0x88 && !o[0] && d->w == wd && uses[a] == 2) {
                        in->a = o[1], in->b = o[2];
                        did = 1;
                    } else if ((k = xk_movm(f, a, &es)) && XK_PP(in->imm) == 1 && !in->k
                               && es == ((key & 1 ? 4 : 1) << XK_W(in->imm)) && ir_def(f, a)->w == wd
                               && ir_def(f, k) && ir_def(f, k)->w <= in->w) {
                        ir_alias(f, in, k);
                        did = 1;
                    }
                } else if ((key == XK_K(2, 2, 0x29) || key == XK_K(2, 2, 0x39)) && (k = xk_movm(f, b, &es))
                           && es == (key == XK_K(2, 2, 0x29) ? 1 : 4) << XK_W(in->imm)
                           && ir_def(f, b)->w >= (in->imm & XE_L2 ? 512 : in->imm >> 12 & 1 ? 256 : 128)
                           && ir_def(f, k) && ir_def(f, k)->w <= in->w) {
                    /* a mask to a vector and back */
                    ir_alias(f, in, k);
                    did = 1;
                }
                n += did;
                if (did || !in->k)
                    continue;
            }
            if (cls == XW_E && in->k && (d = ir_def(f, ir_res(f, in->k))) && xk_isto(d) && ir_constv(f, d->b, &m)
                && (m & (d->w >= 64 ? -1 : ((int64_t)1 << d->w) - 1)) == (d->w >= 64 ? -1 : ((int64_t)1 << d->w) - 1)) {
                /* every element: no mask */
                XForm o;
                es = xk_esz(in);
                if (xf_get(&o, XE_ROW(in->imm)) && !(o.v.flags & VF_KREQ)
                    && !xe_pack(XK_MAP(in->imm), XK_OPC(in->imm)) && (in->t == IRT_K ? in->w : in->w / 8 / (es ? es : 1)) <= d->w) {
                    in->k = 0, in->imm &= ~XE_Z;
                    if (!o.rd)
                        in->c = 0;
                    if (key == XK_K(2, 1, 0x64) || key == XK_K(2, 1, 0x65) || key == XK_K(2, 1, 0x66))
                        in->imm = xk_enc(XK_K(1, 2, 0x6f), 0, in->w, -1), in->a = 0;
                    n++;
                    continue;
                }
            }
            if (cls == XW_E && !in->k && !in->c && !in->a && (key == XK_K(1, 1, 0x6f) || key == XK_K(1, 2, 0x6f)) && xk_fits(f, in->b, in->w)) {
                ir_alias(f, in, ir_res(f, in->b));
                n++;
                continue;
            }
            if (cls == XW_E && in->t == IRT_V && in->k && in->c && !(in->imm & XE_Z) && xk_zero(f, in->c)) {
                XForm o;
                if (xf_get(&o, XE_ROW(in->imm)) && !o.rd && !(o.v.flags & VF_KREQ)) {
                    in->c = 0, in->imm |= XE_Z;
                    n++;
                }
            }
            if (in->t != IRT_V)
                continue;
            if (cls == XW_E && in->k) {
                n += xk_blend(f, in, uses) || xk_logic(f, i, j, uses);
                continue;
            }
            if (cls == XW_BIN || cls == XW_E) {
                int s, w = in->w;
                a = ir_res(f, in->a), b = ir_res(f, in->b);
                if (a && b && !in->c && (key == XK_K(1, 1, 0xfe) || key == XK_K(1, 1, 0xd4) || key == XK_K(1, 1, 0xfa)
                                         || key == XK_K(1, 1, 0xfb)))
                    for (s = 0; s < 2; s++) {
                        /* x + or - what a mask left of y: masked, merging
                           into x */
                        int x = s ? b : a, y = s ? a : b, one[1];
                        d = xk_vop(f, y);
                        if ((s && (key & 255) >= 0xfa && (key & 255) <= 0xfb) || !d || x == y || uses[y] != 1
                            || XE_CLS(d->imm) != XW_E || !(d->imm & XE_Z) || d->c || !d->k || d->w != w
                            || XK_MAP(d->imm) != 1 || XK_OPC(d->imm) != 0x6f || (XK_PP(d->imm) != 1 && XK_PP(d->imm) != 2))
                            continue;
                        es = xk_esz(d);
                        one[0] = 1;
                        /* (in: read once as xk_maskable asks) */
                        {
                            int64_t save = uses[in->dst];
                            uses[in->dst] = one[0];
                            e = xk_maskable(f, in->dst, w, es, uses);
                            uses[in->dst] = (int)save;
                        }
                        if (!e)
                            continue;
                        in->imm = e, in->a = x, in->b = ir_res(f, d->b), in->k = d->k, in->c = x;
                        did = 1;
                        break;
                    }
                if (did) {
                    n++;
                    continue;
                }
                if (xk_logic(f, i, j, uses))
                    n++;
            }
        }
    if (n)
        n = 1;
    pecc_free(uses);
    return n;
}

/* whether vector instruction in may run in a round it did not (no
   floating flags, no constant that costs nothing): LICM's */
static int xk_hoist(IRIns *in)
{
    int cls = XE_CLS(in->imm), map = XK_MAP(in->imm), opc = XK_OPC(in->imm), pp = XK_PP(in->imm);
    if (cls == XW_ZERO || cls == XW_ONES || in->w > 512)
        return 0;
    if (cls != XW_E && cls != XW_BIN && cls != XW_UN && cls != XW_SHI && cls != XW_EXTR128 && cls != XW_INS)
        return 0;
    if (map == 1)
        return pp == 1 ? (opc >= 0x60 && opc != 0xc2 && opc != 0xe6) || opc == 0x28 || opc == 0x14 || opc == 0x15
            : (opc == 0x92 || opc == 0x93 || (opc >= 0x41 && opc <= 0x4b) || opc == 0x90
               || (opc == 0x70 && pp >= 2) || (opc == 0xc6 && !pp) || (opc == 0x6f && pp >= 2));
    if (map == 2)
        return (opc <= 0x0d || (opc >= 0x16 && opc <= 0x2b) || (opc >= 0x30 && opc <= 0x41) || (opc >= 0x44 && opc <= 0x47)
                || (opc >= 0x58 && opc <= 0x7d && opc != 0x72) || opc == 0x8d)
            && !(opc == 0x13 || opc == 0x2c || opc == 0x2d);
    return opc == 0x25 || opc == 0x00 || opc == 0x01 || opc == 0x03 || opc == 0x04 || opc == 0x05 || opc == 0x06
        || opc == 0x0e || opc == 0x0f || (opc >= 0x18 && opc <= 0x1b) || opc == 0x1e || opc == 0x1f || (opc >= 0x38 && opc <= 0x3b)
        || opc == 0x3e || opc == 0x3f || opc == 0x23 || opc == 0x43 || opc == 0x02 || opc == 0x46;
}

/* whether instruction in may write memory a load reads, or end it */
static int xk_wall(IRIns *in)
{
    return in->op != IR_NOP && in->op != IR_LOAD && !ir_pure(in) && in->op != IR_ADDR && in->op != IR_ENTRY
        && in->op != IR_UNDEF;
}

/* load ld (block bi) moved right before index at, when nothing between
   writes memory. Its new index, or -1 */
static int xk_sink_load(IRFunc *f, int bi, int v, int at)
{
    IRBlock *b = &f->b[bi];
    int j = f->v[v].idx, i;
    IRIns ld;
    if (f->v[v].block != bi || j >= at || b->ins[j].dst != v)
        return -1;
    for (i = j + 1; i < at; i++)
        if (xk_wall(&b->ins[i]) && !b->ins[j].ro)
            return -1;
    ld = b->ins[j];
    for (i = j; i < at - 1; i++) {
        b->ins[i] = b->ins[i + 1];
        if (b->ins[i].dst)
            f->v[b->ins[i].dst].idx = i;
    }
    b->ins[at - 1] = ld;
    f->v[v].idx = at - 1;
    return at - 1;
}

/* whether d gives a flag of kortest or ktest (the /digit field: 0 ZF, 1
   CF, 2 not ZF, 3 not CF) */
static int xk_flag(IRIns *d)
{
    return d->op == IR_VOP && XE_CLS(d->imm) == XW_E && d->t == IRT_I64 && XK_MAP(d->imm) == 1
        && (XK_OPC(d->imm) == 0x98 || XK_OPC(d->imm) == 0x99);
}

/* a comparison of a mask's integer with zero or all ones, as kortest or
   ktest of the mask registers; 1 when it is */
static int xk_test(IRFunc *f, int i, int j, const int *uses)
{
    IRIns *in = &f->b[i].ins[j], *d;
    int v = ir_res(f, in->a), k = xk_from(f, v), k2 = 0, kw, cf = 0, opc = 0x98;
    int64_t m, e;
    if ((in->cc != IRC_EQ && in->cc != IRC_NE) || !ir_constv(f, in->b, &m) || in->w < 32)
        return 0;
    d = ir_def(f, v);
    if (!d || uses[v] != 1)
        return 0;
    if (!m && !k && !xk_flag(d)) {
        /* the low bits of masks' logic, or of its complement: none is set,
           or all are */
        int x = v, w = in->w, not = 0, q;
        IRIns *t = d;
        for (q = 0; q < 4; q++) {
            int64_t c, all = w >= 64 ? -1 : ((int64_t)1 << w) - 1;
            /* (a complement of a narrower value has ones above it: never 0) */
            if (t->op == IR_ZEXT && (t->w == w || (t->w < w && !not)))
                w = t->w, x = ir_res(f, t->a);
            else if (t->op == IR_XOR && t->w >= w && ir_constv(f, t->b, &c) && (c & all) == all)
                not ^= 1, x = ir_res(f, t->a);
            else if (t->op == IR_NOT && t->w >= w)
                not ^= 1, x = ir_res(f, t->a);
            else
                break;
            t = ir_def(f, x);
            if (!t || t->t != IRT_I64 || uses[x] != 1)
                return 0;
        }
        if (x != v && xk_mbits(f, x, 0) <= w) {
            v = x, d = t, k = xk_from(f, v);
            if (not)
                m = w >= 64 ? -1 : ((int64_t)1 << w) - 1;
        }
    }
    if (!m && xk_flag(d)) {
        /* (kortest's own flag, tested) */
        int a = d->a, b = d->b;
        e = d->imm ^ (in->cc == IRC_EQ ? (int64_t)2 << 19 : 0);
        in->op = IR_VOP, in->t = IRT_I64, in->w = 32, in->a = a, in->b = b, in->cc = 0, in->imm = e;
        return 1;
    }
    if (!k && ((d->op == IR_AND && m == 0) || d->op == IR_OR)) {
        /* of two masks */
        k = xk_from(f, d->a), k2 = xk_from(f, d->b);
        if (!k || !k2 || d->w < 32 || uses[ir_res(f, d->a)] != 1 || uses[ir_res(f, d->b)] != 1)
            return 0;
        opc = d->op == IR_AND ? 0x99 : 0x98;
        kw = ir_def(f, k)->w > ir_def(f, k2)->w ? ir_def(f, k)->w : ir_def(f, k2)->w;
        if (opc == 0x99 && kw <= 16 && !(vec_isa & ISA_AVX512DQ))
            return 0;
    } else if (k)
        kw = ir_def(f, k)->w, k2 = k;
    else
        return 0;
    if (kw > in->w)
        return 0;
    if (m) {
        /* all ones: the carry */
        int64_t all = kw >= 64 ? -1 : ((int64_t)1 << kw) - 1;
        if (kw != xk_kbits(kw) || (in->w == 64 ? m : m & 0xffffffff) != all)
            return 0;
        cf = 1;
    }
    e = xk_kenc(opc, kw);
    if (!e)
        return 0;
    in->op = IR_VOP, in->t = IRT_I64, in->w = 32, in->a = k, in->b = k2;
    in->imm = e | (int64_t)(cf | (in->cc == IRC_NE) << 1) << 19;
    in->cc = 0;
    return 1;
}

/* the instruction's forms for its operands: see above */
static int xk_late(IRFunc *f)
{
    int i, j, n = 0, *uses;
    unsigned char *selc;    /* conditions a cmp and what reads its flags are made of */
    if (!f->vmode || !xa_x32)
        return 0;
    uses = pecc_malloc(f->nvals * sizeof *uses);
    ir_count_uses(f, uses);
    selc = pecc_mallocz(f->nvals);
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++)
            if (b->ins[j].op == IR_SELECT)
                selc[ir_res(f, b->ins[j].a)] = 1;
        if (b->term == IRT_CBR) {
            for (j = b->nins - 1; j >= 0 && b->ins[j].op == IR_NOP; j--)
                ;
            /* (a comparison the branch cannot have its flags of) */
            if (ir_res(f, b->cond) && !(j >= 0 && b->ins[j].dst == ir_res(f, b->cond) && uses[b->ins[j].dst] == 1))
                selc[ir_res(f, b->cond)] = 1;
        }
    }
    for (i = 0; i < f->nblocks; i++) {
        IRBlock *b = &f->b[i];
        for (j = 0; j < b->nins; j++) {
            IRIns *in = &b->ins[j], *d, *ld;
            XForm o;
            int x, es, cls = XE_CLS(in->imm), y;
            int64_t e;
            if (in->op == IR_ICMP) {
                if (!selc[in->dst])
                    n += xk_test(f, i, j, uses);
                continue;
            }
            if (in->op == IR_VOP && cls == XW_E && !in->k && XK_KEY(in->imm) == XK_K(2, 1, 0x7c)) {
                /* a broadcast of an integer loaded for it: of memory */
                int l = ir_res(f, in->b);
                int64_t e2 = xk_enc(XK_K(2, 1, XK_W(in->imm) ? 0x59 : 0x58), XK_W(in->imm), in->w, -1);
                ld = ir_def(f, l);
                if (ld && ld->op == IR_LOAD && ld->t == IRT_I64 && !ld->vol && uses[l] == 1 && f->v[l].block == i
                    && ld->m.kind != IRA_TLS && e2 && ld->w == (XK_W(in->imm) ? 64 : 32) && xk_sink_load(f, i, l, j) >= 0) {
                    ir_def(f, l)->t = IRT_F64;
                    f->v[l].t = IRT_F64;
                    in->imm = e2;
                    n++;
                }
                continue;
            }
            if (in->op != IR_VOP || (cls != XW_E && cls != XW_BIN && cls != XW_UN && cls != XW_FMA) || !in->b)
                continue;
            if (cls == XW_FMA && !(XK_OPC(in->imm) & 1 && (XK_OPC(in->imm) & 15) >= 9)) {
                /* packed: as XW_E, whose operand may be in memory */
                e = xk_enc(XK_KEY(in->imm), XK_W(in->imm), in->w, -1);
                if (e)
                    in->imm = e, cls = XW_E, n++;
            }
            if (cls == XW_FMA)
                continue;
            /* a load or a broadcast's as the second operand of a
               commutative one */
            if (in->a && xk_commut(in->imm)) {
                int s;
                for (s = 0; s < 2; s++) {
                    x = ir_res(f, s ? in->a : in->b), y = ir_res(f, s ? in->b : in->a);
                    d = ir_def(f, x);
                    if (x != y && uses[x] == 1 && d
                        && ((d->op == IR_LOAD && !d->vol)
                            || (d->op == IR_VOP && d->t == IRT_V && xv_bcast1(XK_MAP(d->imm), XK_OPC(d->imm), XK_PP(d->imm)))))
                        break;
                }
                if (s == 1)
                    in->a = y, in->b = x;
            }
            x = ir_res(f, in->b);
            d = ir_def(f, x);
            if (!d || uses[x] != 1)
                continue;
            if (d->op == IR_VOP && d->t == IRT_V && !d->k && !(d->imm & XE_B) && (es = xv_bcast1(XK_MAP(d->imm), XK_OPC(d->imm), XK_PP(d->imm))) >= 32
                && d->w == in->w && ir_res(f, in->a) != x && ir_res(f, in->c) != x) {
                /* {1toN}: its instruction's elements the broadcast's */
                int l = ir_res(f, d->b), one = uses[in->dst];
                ld = ir_def(f, l);
                if (!ld || ld->op != IR_LOAD || ld->t != IRT_F64 || ld->vol || ld->w != es || uses[l] != 1 || ld->m.kind == IRA_TLS
                    || f->v[l].block != i || f->v[x].block != i)
                    continue;
                if (cls != XW_E) {
                    uses[in->dst] = 1;
                    e = xk_maskable(f, in->dst, in->w, es / 8, uses);
                    uses[in->dst] = one;
                } else
                    e = in->imm;
                if (!e || (e & XE_B) || !xf_get(&o, XE_ROW(e)) || o.v.tup != T_FV || o.v.esz != es / 8 || o.mr != 'M' || o.dst == 'M')
                    continue;
                if (xk_sink_load(f, i, l, j) < 0)
                    continue;
                in = &b->ins[j];
                in->imm = e | XE_B | XE_BC, in->b = l;
                uses[x] = 0;
                n++;
                continue;
            }
            if (d->op == IR_LOAD && (d->t == IRT_V || d->t == IRT_F64) && !d->vol && d->m.kind != IRA_TLS
                && f->v[x].block == i && ir_res(f, in->a) != x && ir_res(f, in->c) != x && f->v[x].idx < j - 1)
                n += xk_sink_load(f, i, x, j) >= 0;
        }
    }
    /* logic of masks read as an integer (what xk_test left) */
    if (n)
        ir_dce(f);
    uses = pecc_realloc(uses, f->nvals * sizeof *uses);
    ir_count_uses(f, uses);
    for (i = 0; i < f->nblocks && !f->fail; i++)
        for (j = 0; j < f->b[i].nins && !f->fail; j++)
            if (f->b[i].ins[j].dst && xk_logick(f, i, &j, uses))
                n++;
    pecc_free(selc);
    pecc_free(uses);
    if (n && !f->fail)
        ir_dce(f);
    return n;
}
